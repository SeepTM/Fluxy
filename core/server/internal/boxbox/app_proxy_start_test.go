package boxbox_test

import (
	"context"
	"testing"

	"github.com/sagernet/sing-box/include"
	"github.com/sagernet/sing-box/option"
	"github.com/sagernet/sing/common/json"
	"nekobox_core/internal/boxbox"
)

// A plain local application-routing configuration must start the same custom
// Box runtime used by the desktop RPC server, not just the standalone CLI.
// This intentionally has no TUN, system proxy, remote DNS or external traffic.
func TestAppProxyCustomBoxStart(t *testing.T) {
	ctx := include.Context(context.Background())
	const config = `{"log":{"level":"error"},"inbounds":[{"type":"mixed","tag":"mixed-in","listen":"127.0.0.1","listen_port":0}],"outbounds":[{"type":"socks","tag":"proxy","server":"127.0.0.1","server_port":30001,"version":"5"},{"type":"direct","tag":"direct"}],"route":{"find_process":true,"final":"direct","rules":[{"process_name":["Telegram.exe"],"action":"route","outbound":"proxy"}]}}`
	options, err := json.UnmarshalExtendedContext[option.Options](ctx, []byte(config))
	if err != nil {
		t.Fatal(err)
	}
	instance, err := boxbox.New(boxbox.Options{Context: ctx, Options: options})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = instance.Close() })
	if err := instance.Start(); err != nil {
		t.Fatal(err)
	}
}
