package boxbox_test

import (
	"context"
	"testing"

	"github.com/sagernet/sing-box/include"
	"github.com/sagernet/sing-box/option"
	"github.com/sagernet/sing/common/json"
)

// Parse-only tests: no box.New(), Start(), network, driver, TUN or OS configuration.
func TestNativeTunConfigParseOffline(t *testing.T) {
	ctx := include.Context(context.Background())
	const config = `{"inbounds":[{"type":"tun","tag":"tun-in","interface_name":"NekoBox-QA-NOT-STARTED","auto_route":true,"mtu":1500,"stack":"gvisor","strict_route":true,"address":["172.19.0.1/24"],"route_exclude_address":[]}],"outbounds":[{"type":"socks","tag":"proxy","server":"127.0.0.1","server_port":30001,"version":"5"},{"type":"direct","tag":"direct"}],"route":{"final":"proxy","rules":[{"protocol":"dns","action":"hijack-dns"}]}}`
	opts, err := json.UnmarshalExtendedContext[option.Options](ctx, []byte(config))
	if err != nil {
		t.Fatal(err)
	}
	if len(opts.Inbounds) != 1 || opts.Inbounds[0].Type != "tun" || opts.Inbounds[0].Tag != "tun-in" {
		t.Fatalf("ordinary TUN inbound not registered")
	}
	tun, ok := opts.Inbounds[0].Options.(*option.TunInboundOptions)
	if !ok || tun.Stack != "gvisor" || !tun.AutoRoute || !tun.StrictRoute || len(tun.Address) != 1 {
		t.Fatalf("invalid parsed tun options")
	}
	if opts.Route == nil || opts.Route.Final != "proxy" || len(opts.Route.Rules) != 1 {
		t.Fatalf("TUN must default to proxy")
	}
}

func TestNativeAppProxyConfigParseOffline(t *testing.T) {
	ctx := include.Context(context.Background())
	const config = `{"inbounds":[{"type":"mixed","tag":"app-proxy-in","listen":"127.0.0.1","listen_port":20868}],"outbounds":[{"type":"socks","tag":"proxy","server":"127.0.0.1","server_port":30001,"version":"5"},{"type":"direct","tag":"direct"}],"route":{"final":"proxy","rules":[{"inbound":["app-proxy-in"],"action":"route","outbound":"proxy"},{"protocol":"dns","action":"hijack-dns"}]}}`
	opts, err := json.UnmarshalExtendedContext[option.Options](ctx, []byte(config))
	if err != nil {
		t.Fatal(err)
	}
	if len(opts.Inbounds) != 1 || opts.Inbounds[0].Type != "mixed" || opts.Inbounds[0].Tag != "app-proxy-in" {
		t.Fatalf("app-only config includes an unexpected inbound")
	}
	if opts.Route == nil || len(opts.Route.Rules) != 2 || opts.Route.Final != "proxy" {
		t.Fatalf("app-only proxy route not parsed")
	}
}
