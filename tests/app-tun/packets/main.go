// Isolated IP links. Only gVisor sockets, no host NIC or system resolver.
package main

import (
	"context"
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"sync"
	"time"

	"github.com/miekg/dns"
	"github.com/sagernet/gvisor/pkg/buffer"
	"github.com/sagernet/gvisor/pkg/tcpip"
	"github.com/sagernet/gvisor/pkg/tcpip/adapters/gonet"
	"github.com/sagernet/gvisor/pkg/tcpip/link/channel"
	"github.com/sagernet/gvisor/pkg/tcpip/network/ipv4"
	"github.com/sagernet/gvisor/pkg/tcpip/network/ipv6"
	"github.com/sagernet/gvisor/pkg/tcpip/stack"
	"github.com/sagernet/gvisor/pkg/tcpip/transport/tcp"
	"github.com/sagernet/gvisor/pkg/tcpip/transport/udp"
	"github.com/sagernet/sing-box/adapter"
	"github.com/sagernet/sing-box/option"
	"github.com/sagernet/sing-box/route/rule"
	"github.com/sagernet/sing/common/json"
)

func check(e any) {
	if e != nil {
		panic(e)
	}
}

type policy struct{ routes, resolvers []adapter.Rule }

func load(file string) policy {
	b, e := os.ReadFile(file)
	check(e)
	var cfg struct {
		Rules []option.Rule
		DNS   []option.DNSRule
	}
	ctx := context.Background()
	check(json.UnmarshalContext(ctx, b, &cfg))
	var p policy
	for _, spec := range cfg.Rules {
		r, e := rule.NewRule(ctx, nil, spec, true)
		check(e)
		p.routes = append(p.routes, r)
	}
	for _, spec := range cfg.DNS {
		r, e := rule.NewDNSRule(ctx, nil, spec, true, false)
		check(e)
		p.resolvers = append(p.resolvers, r)
	}
	return p
}
func (p policy) route(path, network string, port uint16) string {
	m := adapter.InboundContext{Inbound: "tun-in", Network: network, ProcessInfo: &adapter.ConnectionOwner{ProcessPath: path}}
	m.Destination.Port = port
	for _, r := range p.routes {
		m.ResetRuleCache()
		if !r.Match(&m) {
			continue
		}
		switch a := r.Action().(type) {
		case *rule.RuleActionRoute:
			return a.Outbound
		case *rule.RuleActionReject:
			return "reject"
		case *rule.RuleActionHijackDNS:
			for _, d := range p.resolvers {
				m.ResetRuleCache()
				if d.Match(&m) {
					return d.Action().(*rule.RuleActionDNSRoute).Server
				}
			}
			panic("missing DNS route")
		}
	}
	return "direct"
}

type host struct {
	s  *stack.Stack
	ep *channel.Endpoint
	ip tcpip.Address
}

func newHost(v6 bool, id byte, proto tcpip.NetworkProtocolNumber) host {
	s := stack.New(stack.Options{NetworkProtocols: []stack.NetworkProtocolFactory{ipv4.NewProtocol, ipv6.NewProtocol}, TransportProtocols: []stack.TransportProtocolFactory{tcp.NewProtocol, udp.NewProtocol}})
	ep := channel.New(256, 1500, "")
	check(s.CreateNIC(1, ep))
	addr := tcpip.AddrFrom4([4]byte{192, 0, 2, id})
	bits := 24
	if v6 {
		addr = tcpip.AddrFrom16([16]byte{0x20, 1, 0x0d, 0xb8, 15: id})
		bits = 64
	}
	prefix := tcpip.AddressWithPrefix{Address: addr, PrefixLen: bits}
	check(s.AddProtocolAddress(1, tcpip.ProtocolAddress{Protocol: proto, AddressWithPrefix: prefix}, stack.AddressProperties{}))
	s.SetRouteTable([]tcpip.Route{{Destination: prefix.Subnet(), NIC: 1}})
	return host{s, ep, addr}
}
func capture(file string) *os.File {
	f, e := os.Create(file)
	check(e)
	check(binary.Write(f, binary.LittleEndian, [6]uint32{0xa1b2c3d4, 0x00040002, 0, 0, 65535, 101}))
	return f
}
func pump(ctx context.Context, wg *sync.WaitGroup, src, dst host, f *os.File, drop bool) {
	defer wg.Done()
	for {
		pkt := src.ep.ReadContext(ctx)
		if pkt == nil {
			return
		}
		v := pkt.ToView()
		raw := append([]byte(nil), v.AsSlice()...)
		v.Release()
		proto := pkt.NetworkProtocolNumber
		pkt.DecRef()
		if f != nil {
			now := time.Now()
			n := uint32(len(raw))
			check(binary.Write(f, binary.LittleEndian, [4]uint32{uint32(now.Unix()), uint32(now.Nanosecond() / 1000), n, n}))
			_, e := f.Write(raw)
			check(e)
		}
		if !drop {
			in := stack.NewPacketBuffer(stack.PacketBufferOptions{Payload: buffer.MakeWithData(raw)})
			dst.ep.InjectInbound(proto, in)
			in.DecRef()
		}
	}
}
func exchange(v6, drop bool, network string, port uint16, label string, f *os.File) {
	proto := ipv4.ProtocolNumber
	if v6 {
		proto = ipv6.ProtocolNumber
	}
	client, server := newHost(v6, 1, proto), newHost(v6, 2, proto)
	defer client.s.Close()
	defer server.s.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	var wg sync.WaitGroup
	wg.Add(2)
	go pump(ctx, &wg, client, server, f, drop)
	go pump(ctx, &wg, server, client, nil, false)
	defer func() { cancel(); wg.Wait() }()
	addr := tcpip.FullAddress{NIC: 1, Addr: server.ip, Port: port}
	var c net.Conn
	var e error
	var peer net.Conn
	if network == "tcp" {
		l, e := gonet.ListenTCP(server.s, addr, proto)
		check(e)
		defer l.Close()
		c, e = gonet.DialContextTCP(ctx, client.s, addr, proto)
		check(e)
		peer, e = l.Accept()
		check(e)
	} else {
		peer, e = gonet.DialUDP(server.s, &addr, nil, proto)
		check(e)
		c, e = gonet.DialUDP(client.s, nil, &addr, proto)
		check(e)
	}
	defer c.Close()
	defer peer.Close()
	timeout := 2 * time.Second
	if drop {
		timeout = 100 * time.Millisecond
	}
	check(peer.SetReadDeadline(time.Now().Add(timeout)))
	data := []byte(label + ".test")
	if port == 53 {
		typ := uint16(dns.TypeA)
		if v6 {
			typ = dns.TypeAAAA
		}
		q := new(dns.Msg).SetQuestion(label+".test.", typ)
		data, e = q.Pack()
		check(e)
		if network == "tcp" {
			data = append([]byte{0, byte(len(data))}, data...)
		}
	}
	_, e = c.Write(data)
	check(e)
	b := make([]byte, len(data))
	_, e = io.ReadFull(peer, b)
	if drop {
		if err, ok := e.(net.Error); !ok || !err.Timeout() {
			panic("link outage failed")
		}
		return
	}
	check(e)
	if string(data) != string(b) {
		panic("wire payload changed")
	}
	if port == 53 {
		if network == "tcp" {
			b = b[2:]
		}
		var msg dns.Msg
		check(msg.Unpack(b))
		if msg.Question[0].Name != label+".test." {
			panic("DNS mismatch")
		}
	}
}
func main() {
	p := load(os.Args[1])
	direct := capture(filepath.Join(os.Args[2], "direct.pcap"))
	defer direct.Close()
	proxy := capture(filepath.Join(os.Args[2], "proxy.pcap"))
	defer proxy.Close()
	for _, v6 := range []bool{false, true} {
		for _, netw := range []string{"tcp", "udp"} {
			for _, owner := range []struct{ name, path string }{
				{"selected", `C:\Apps\Browser.exe`}, {"discord", `C:\Other\Discord.exe`}, {"shared", `C:\Windows\System32\svchost.exe`}, {"unknown", ""},
			} {
				for _, port := range []uint16{53, 443} {
					tag := p.route(owner.path, netw, port)
					var f *os.File
					switch tag {
					case "reject":
						if owner.name != "unknown" {
							panic(tag)
						}
						continue
					case "direct", "dns-direct":
						f = direct
					case "proxy", "dns-remote":
						f = proxy
					default:
						panic(tag)
					}
					exchange(v6, false, netw, port, owner.name, f)
					if netw == "udp" && owner.name == "selected" {
						exchange(v6, true, netw, port, "outage", f)
					}
				}
			}
		}
	}
	fmt.Println("isolated TCP/UDP IPv4/IPv6 payloads delivered, outage controls dropped")
}
