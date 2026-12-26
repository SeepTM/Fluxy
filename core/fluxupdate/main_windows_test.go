package main

import (
	"archive/zip"
	"crypto/sha256"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"testing"
)

func TestProtectedFiles(t *testing.T) {
	for _, name := range []string{"settings/window.ini", "settings/iblis.leveldb/CURRENT", "AppProxySelection.json", "subscription-id", "public/../settings/window.ini", `public\..\Fluxy.exe`, "public/file:stream", "C:/test.dll", "../test.dll", "public/.. /file"} {
		if allowed(name) {
			t.Fatal(name)
		}
	}
}

func TestRollbackAndSettings(t *testing.T) {
	root := t.TempDir()
	backup := t.TempDir()
	stage := t.TempDir()
	files := []string{"settings/iblis.leveldb/CURRENT", "settings/fluxy-history.json", "settings/window.ini", "settings/resources/file.dat", "AppProxySelection.json", "subscription-id", "Fluxy.exe"}
	for _, n := range files {
		p := filepath.Join(root, n)
		if err := os.MkdirAll(filepath.Dir(p), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, []byte(n), 0600); err != nil {
			t.Fatal(err)
		}
	}
	if err := snapshot(root, backup); err != nil {
		t.Fatal(err)
	}
	names := []string{"new.dll", "Fluxy.exe"}
	for _, n := range names {
		if err := os.WriteFile(filepath.Join(stage, n), []byte("new"), 0600); err != nil {
			t.Fatal(err)
		}
	}
	fail := errors.New("restart failed")
	if err := replace(root, stage, backup, names, func() error { return fail }); err != fail {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(root, "new.dll")); !os.IsNotExist(err) {
		t.Fatal(err)
	}
	for i, n := range files {
		for _, dir := range []string{root, backup} {
			if dir == backup && i == len(files)-1 {
				continue
			}
			b, err := os.ReadFile(filepath.Join(dir, n))
			if err != nil || string(b) != n {
				t.Fatal(n, err)
			}
		}
	}
}

func TestInvalidArchive(t *testing.T) {
	dir := t.TempDir()
	p := filepath.Join(dir, "release.zip")
	f, err := os.Create(p)
	if err != nil {
		t.Fatal(err)
	}
	z := zip.NewWriter(f)
	if _, err = z.Create("Fluxy/settings/window.ini"); err != nil {
		t.Fatal(err)
	}
	z.Close()
	f.Close()
	b, _ := os.ReadFile(p)
	digest := fmt.Sprintf("%x", sha256.Sum256(b))
	for _, d := range []string{"bad", digest} {
		if _, err := unpack(p, d, dir); err == nil {
			t.Fatal("accepted invalid archive")
		}
	}
	if _, err := os.Stat(filepath.Join(dir, "settings")); !os.IsNotExist(err) {
		t.Fatal(err)
	}
}
