// Offline rule evaluation. No router start, sockets, real PID lookup or TUN.
package main

import (
	"context"
	"fmt"
	"github.com/sagernet/sing-box/adapter"
	"github.com/sagernet/sing-box/option"
	"github.com/sagernet/sing-box/route/rule"
	"github.com/sagernet/sing/common/json"
	"os"
	"sort"
	"syscall"
	"time"
	"unsafe"
)

func must(e error) {
	if e != nil {
		panic(e)
	}
}

var timer = syscall.NewLazyDLL("kernel32.dll").NewProc("QueryPerformanceCounter")

func ticks() int64 { var n int64; timer.Call(uintptr(unsafe.Pointer(&n))); return n }
func main() {
	var freq int64
	syscall.NewLazyDLL("kernel32.dll").NewProc("QueryPerformanceFrequency").Call(uintptr(unsafe.Pointer(&freq)))
	for _, file := range os.Args[1:] {
		for _, general := range []bool{false, true} {
			var input struct {
				Tun   option.TunInboundOptions
				Rules []option.Rule
				DNS   []option.DNSRule
			}
			raw, e := os.ReadFile(file)
			must(e)
			must(json.UnmarshalContext(context.Background(), raw, &input))
			var rules, dns []adapter.Rule
			for _, spec := range input.Rules {
				if !general && (spec.Type == "logical" || len(spec.DefaultOptions.Network) > 0) {
					continue
				}
				r, e := rule.NewRule(context.Background(), nil, spec, true)
				must(e)
				rules = append(rules, r)
			}
			for _, spec := range input.DNS {
				r, e := rule.NewDNSRule(context.Background(), nil, spec, true, false)
				must(e)
				dns = append(dns, r)
			}
			const total = 240000
			times := make([]int64, total)
			wrong, scans, unknown, direct, selected, dnsbad := 0, 0, 0, 0, 0, 0
			start := time.Now()
			for i := 0; i < total; i++ {
				m := adapter.InboundContext{Inbound: "tun-in", Network: "udp"}
				if i%2 != 0 {
					m.Network = "tcp"
				}
				m.Destination.Port = uint16(1024 + i%50000)
				path, want := "C:\\Other\\Voice.exe", "direct"
				switch (i / 2) % 10 {
				case 0:
					path, want = "C:\\Apps\\Browser.exe", "proxy"
				case 1:
					path, want = "C:\\APPS\\Work\\Call.exe", "z-call"
				case 2:
					path, want = "C:\\Apps\\Work\\Other.exe", "z-work"
				case 3:
					path, want = "C:\\Tools\\Test App.exe", "proxy"
				case 4:
					path = "C:\\Apps-old\\Other.exe"
				case 5:
					path = "C:\\Outside\\Temp.exe"
				case 6:
					path = ""
					unknown++
					if general && m.Network == "udp" {
						want = "proxy"
					}
				case 7:
					m.Destination.Port = 53
					want = "dns-direct"
				case 8:
					m.Destination.Port = 53
					path = "C:\\Apps\\Browser.exe"
					want = "dns-remote"
				case 9:
					m.Inbound = "mixed-in"
					if general && m.Network == "udp" {
						want = "proxy"
					}
				}
				if path != "" {
					m.ProcessInfo = &adapter.ConnectionOwner{ProcessPath: path}
				}
				before := ticks()
				got := "direct"
				for _, r := range rules {
					m.ResetRuleCache()
					if !r.Match(&m) {
						continue
					}
					switch a := r.Action().(type) {
					case *rule.RuleActionSniff:
						scans++
						continue
					case *rule.RuleActionRoute:
						got = a.Outbound
					case *rule.RuleActionHijackDNS:
						got = "dns-remote"
						for _, d := range dns {
							m.ResetRuleCache()
							if d.Match(&m) {
								got = d.Action().(*rule.RuleActionDNSRoute).Server
								break
							}
						}
					default:
						panic("action")
					}
					break
				}
				times[i] = (ticks() - before) * 1000000000 / freq
				if got != want {
					wrong++
					if m.Destination.Port == 53 {
						dnsbad++
					} else if want == "direct" {
						direct++
					} else {
						selected++
					}
					if wrong < 3 {
						fmt.Println("case", (i/2)%10, m.Network, got, "expected", want)
					}
				}
			}
			elapsed := time.Since(start)
			sort.Slice(times, func(i, j int) bool { return times[i] < times[j] })
			fmt.Printf("generic=%t stack=%s mtu=%d n=%d elapsed=%v mismatch=%d direct=%d selected=%d dns=%d unknown=%d sniff=%d p50=%d p99=%d max=%d ns\n", general, input.Tun.Stack, input.Tun.MTU, total, elapsed, wrong, direct, selected, dnsbad, unknown, scans, times[total/2], times[total*99/100], times[total-1])
			if input.Tun.Stack == "mixed" && (wrong != 0 || scans != 0) {
				os.Exit(1)
			}
		}
	}
}
