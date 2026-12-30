// Fluxy portable updater. Run the copy in the download directory, never the
// executable being replaced. All writes to the installation stay on one volume.
package main

import (
	"archive/zip"
	"context"
	"crypto/sha256"
	"fmt"
	"io"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

func allowed(name string) bool {
	if !fs.ValidPath(name) || strings.ContainsAny(name, `\:`) || !filepath.IsLocal(filepath.FromSlash(name)) {
		return false
	}
	for _, part := range strings.Split(name, "/") {
		if strings.TrimRight(part, ". ") != part {
			return false
		}
	}
	dir, file, sub := strings.Cut(name, "/")
	if !sub {
		switch name {
		case "Fluxy.exe", "FluxyUpdate.exe", "FluxyCore.exe", "xray.exe", "WinDivert64.sys", "NOTICE.md", "START-HERE.txt", "LICENSE-GPL3.txt", "LICENSE-WinDivert.txt", "srslist.json":
			return true
		}
		return strings.HasSuffix(name, ".dll")
	}
	switch dir {
	case "licenses", "public":
		return true
	case "generic", "iconengines", "imageformats", "networkinformation", "platforms", "styles", "tls":
		return !strings.Contains(file, "/") && strings.HasSuffix(file, ".dll")
	}
	return false
}

func writeNew(path string, src io.Reader) error {
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return err
	}
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return err
	}
	_, err = io.Copy(f, src)
	closeErr := f.Close()
	if err != nil {
		return err
	}
	return closeErr
}

func unpack(archive, digest, stage string) ([]string, error) {
	f, err := os.Open(archive)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	hash := sha256.New()
	n, err := io.Copy(hash, io.LimitReader(f, 512<<20+1))
	if err != nil || n > 512<<20 || fmt.Sprintf("%x", hash.Sum(nil)) != digest {
		return nil, fmt.Errorf("контрольная сумма архива не совпадает")
	}
	z, err := zip.NewReader(f, n)
	if err != nil {
		return nil, err
	}
	var names []string
	seen := map[string]bool{}
	left := uint64(1500 << 20)
	for _, entry := range z.File {
		if entry.FileInfo().IsDir() {
			continue
		}
		name, prefix := strings.CutPrefix(entry.Name, "Fluxy/")
		if name == "nekobox_core.exe" {
			name = "FluxyCore.exe"
		}
		key := strings.ToLower(name)
		if !prefix || !entry.Mode().IsRegular() || !allowed(name) || seen[key] || entry.UncompressedSize64 > left || len(names) >= 4096 {
			return nil, fmt.Errorf("неподдерживаемая структура архива")
		}
		left -= entry.UncompressedSize64
		seen[key] = true
		r, err := entry.Open()
		if err != nil {
			return nil, err
		}
		err = writeNew(filepath.Join(stage, name), r)
		r.Close()
		if err != nil {
			return nil, err
		}
		if name != "Fluxy.exe" {
			names = append(names, name)
		}
	}
	for _, key := range []string{"fluxy.exe", "fluxyupdate.exe", "fluxycore.exe", "xray.exe", "platforms/qwindows.dll", "qt6core.dll", "windivert.dll", "windivert64.sys"} {
		if !seen[key] {
			return nil, fmt.Errorf("в архиве отсутствует %s", key)
		}
	}
	return append(names, "Fluxy.exe"), nil
}

func plain(path string) error {
	p, err := syscall.UTF16PtrFromString(path)
	if err != nil {
		return err
	}
	a, err := syscall.GetFileAttributes(p)
	if err != nil {
		return err
	}
	if a&syscall.FILE_ATTRIBUTE_REPARSE_POINT != 0 {
		return fmt.Errorf("ссылка вместо файла или папки: %s", path)
	}
	return nil
}

func snapshot(root, backup string) error {
	for _, name := range []string{"settings", "AppProxySelection.json", "subscription-id"} {
		src := filepath.Join(root, name)
		if _, err := os.Lstat(src); os.IsNotExist(err) && name != "settings" {
			continue
		}
		err := filepath.WalkDir(src, func(path string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if err = plain(path); err != nil {
				return err
			}
			rel, err := filepath.Rel(root, path)
			if err != nil {
				return err
			}
			if d.IsDir() {
				if rel == `settings\temp` {
					return filepath.SkipDir
				}
				return os.MkdirAll(filepath.Join(backup, rel), 0700)
			}
			f, err := os.Open(path)
			if err != nil {
				return err
			}
			defer f.Close()
			return writeNew(filepath.Join(backup, rel), f)
		})
		if err != nil {
			return err
		}
	}
	return nil
}

// Keep user data in place. Only move entries from the verified runtime list.
func replace(root, stage, backup string, names []string, start func() error) (err error) {
	var undo []func() error
	defer func() {
		if err != nil {
			for i := len(undo) - 1; i >= 0; i-- {
				if e := undo[i](); e != nil {
					err = fmt.Errorf("%w; восстановите файлы из %s: %v", err, backup, e)
				}
			}
		}
	}()
	for _, name := range names {
		target := filepath.Join(root, name)
		old := filepath.Join(backup, name)
		for p := filepath.Dir(target); p != root; p = filepath.Dir(p) {
			if e := plain(p); e != nil && !os.IsNotExist(e) {
				return e
			}
		}
		if err = os.MkdirAll(filepath.Dir(target), 0700); err != nil {
			return err
		}
		if fi, e := os.Lstat(target); e == nil {
			if !fi.Mode().IsRegular() || plain(target) != nil {
				return fmt.Errorf("невозможно заменить %s", name)
			}
			if err = os.MkdirAll(filepath.Dir(old), 0700); err != nil {
				return err
			}
			if err = os.Rename(target, old); err != nil {
				return err
			}
			undo = append(undo, func() error { return os.Rename(old, target) })
		} else if !os.IsNotExist(e) {
			return e
		}
		if err = os.Rename(filepath.Join(stage, name), target); err != nil {
			return err
		}
		undo = append(undo, func() error { return os.Remove(target) })
	}
	return start()
}

func install() error {
	if len(os.Args) != 5 {
		return fmt.Errorf("запустите обновление из Fluxy")
	}
	root := filepath.Clean(os.Args[1])
	pid, err := strconv.ParseUint(os.Args[2], 10, 32)
	if err != nil || !filepath.IsAbs(root) || plain(root) != nil || plain(filepath.Join(root, "Fluxy.exe")) != nil {
		return fmt.Errorf("не найдена папка Fluxy")
	}
	self, err := os.Executable()
	if err != nil {
		return err
	}
	work := filepath.Dir(self)
	archive := filepath.Join(work, "release.zip")
	if filepath.Clean(filepath.Dir(work)) != root || !strings.HasPrefix(filepath.Base(work), ".fluxy-update-") || plain(work) != nil {
		return fmt.Errorf("неверная папка обновления")
	}
	defer os.Remove(archive)
	h, err := syscall.OpenProcess(syscall.SYNCHRONIZE, false, uint32(pid))
	if err == nil {
		defer syscall.CloseHandle(h)
		if status, e := syscall.WaitForSingleObject(h, 90000); e != nil || status != syscall.WAIT_OBJECT_0 {
			return fmt.Errorf("Fluxy ещё работает")
		}
	} else if err != syscall.Errno(87) {
		return err
	}
	stage := filepath.Join(work, "new")
	if err = os.Mkdir(stage, 0700); err != nil {
		return err
	}
	defer os.RemoveAll(stage)
	names, err := unpack(archive, os.Args[3], stage)
	if err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(context.Background(), 45*time.Second)
	defer cancel()
	test := exec.CommandContext(ctx, filepath.Join(stage, "Fluxy.exe"), "--app-proxy-selftest")
	test.Dir = stage
	if err = test.Run(); err != nil {
		return fmt.Errorf("новая версия не прошла самопроверку: %w", err)
	}
	backup, err := os.MkdirTemp(root, "Fluxy-Backup-"+time.Now().Format("20060102-150405")+"-")
	if err != nil {
		return err
	}
	if err = snapshot(root, backup); err != nil {
		return fmt.Errorf("не удалось сохранить настройки: %w", err)
	}
	return replace(root, stage, backup, names, func() error {
		if os.Args[4] != "restart" {
			return nil
		}
		cmd := exec.Command(filepath.Join(root, "Fluxy.exe"))
		cmd.Dir = root
		return cmd.Start()
	})
}

func main() {
	if err := install(); err != nil {
		msg, _ := syscall.UTF16PtrFromString("Не удалось обновить Fluxy.\n" + err.Error())
		title, _ := syscall.UTF16PtrFromString("Fluxy")
		syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(msg)), uintptr(unsafe.Pointer(title)), 0x10)
		os.Exit(1)
	}
}
