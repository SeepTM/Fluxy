// The same userspace reassembly stage as sing-tun Mixed.Start. In-memory
// channel only, no TUN, OS network adapter, DNS, sockets or forwarding.
package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"github.com/sagernet/gvisor/pkg/buffer"
	h "github.com/sagernet/gvisor/pkg/tcpip/header"
	"github.com/sagernet/gvisor/pkg/tcpip/link/channel"
	"github.com/sagernet/gvisor/pkg/tcpip/stack"
	"github.com/sagernet/gvisor/pkg/tcpip/transport/udp"
	tun "github.com/sagernet/sing-tun"
)

func main() {
	ep := channel.New(1024, 1500, "")
	s, e := tun.NewGVisorStack(ep)
	if e != nil {
		panic(e)
	}
	defer s.Close()
	count := 0
	data := make([]byte, 2056)
	be := binary.BigEndian
	be.PutUint16(data, 30001)
	be.PutUint16(data[2:], 32001)
	be.PutUint16(data[4:], uint16(len(data)))
	s.SetTransportProtocolHandler(udp.ProtocolNumber, func(id stack.TransportEndpointID, p *stack.PacketBuffer) bool {
		if id.LocalPort != 32001 || id.RemotePort != 30001 || !bytes.Equal(p.Data().AsRange().ToSlice(), data[8:]) {
			panic("payload")
		}
		count++
		return true
	})
	inject := func(id int, lo, hi int, more bool) {
		b := make([]byte, 20+hi-lo)
		b[0] = 0x45
		b[8] = 64
		b[9] = 17
		be.PutUint16(b[2:], uint16(len(b)))
		be.PutUint16(b[4:], uint16(id))
		flags := uint16(lo / 8)
		if more {
			flags |= 0x2000
		}
		be.PutUint16(b[6:], flags)
		copy(b[12:], []byte{192, 0, 2, 1, 198, 51, 100, 2})
		b4 := h.IPv4(b)
		b4.SetChecksum(^b4.CalculateChecksum())
		copy(b[20:], data[lo:hi])
		pkt := stack.NewPacketBuffer(stack.PacketBufferOptions{Payload: buffer.MakeWithData(b), IsForwardedPacket: true})
		ep.InjectInbound(h.IPv4ProtocolNumber, pkt)
		pkt.DecRef()
	}
	for i := 1; i <= 10000; i++ {
		for j := 8; j < len(data); j++ {
			data[j] = byte(i + j)
		}
		if i%2 == 0 {
			inject(i, 1200, len(data), false)
			inject(i, 0, 1200, true)
		} else {
			inject(i, 0, 1200, true)
			inject(i, 1200, len(data), false)
		}
	}
	fmt.Printf("received=%d/10000\n", count)
	if count != 10000 {
		panic("incomplete")
	}
}
