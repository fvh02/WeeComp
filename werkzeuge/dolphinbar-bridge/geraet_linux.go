package main

import (
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"

	"golang.org/x/sys/unix"
)

// suchen: hidraw-Geräte mit Nintendos Wiimote-Kennung (DolphinBar meldet 057e:0306)
func suchen() []string {
	var l []string
	ues, _ := filepath.Glob("/sys/class/hidraw/hidraw*/device/uevent")
	for _, ue := range ues {
		d, err := os.ReadFile(ue)
		if err != nil {
			continue
		}
		s := strings.ToUpper(string(d))
		if strings.Contains(s, ":0000057E:00000306") || strings.Contains(s, ":0000057E:00000330") {
			l = append(l, "/dev/"+filepath.Base(filepath.Dir(filepath.Dir(ue))))
		}
	}
	sort.Strings(l)
	return l
}

type hidraw struct{ fd int }

// oeffnen: ohne Leserechte auf /dev/hidraw* hilft die udev-Regel aus der README
func oeffnen(pfad string) (geraet, error) {
	fd, err := unix.Open(pfad, unix.O_RDWR|unix.O_NONBLOCK|unix.O_CLOEXEC, 0)
	if err != nil {
		return nil, err
	}
	return &hidraw{fd}, nil
}

func (h *hidraw) Lesen(buf []byte, warte time.Duration) (int, error) {
	p := []unix.PollFd{{Fd: int32(h.fd), Events: unix.POLLIN}}
	n, err := unix.Poll(p, int(warte/time.Millisecond))
	if err == unix.EINTR || n == 0 {
		return 0, nil
	}
	if err != nil {
		return 0, err
	}
	if p[0].Revents&(unix.POLLERR|unix.POLLHUP|unix.POLLNVAL) != 0 {
		return 0, unix.EIO
	}
	m, err := unix.Read(h.fd, buf)
	if err == unix.EAGAIN {
		return 0, nil
	}
	return m, err
}

func (h *hidraw) Schreiben(bericht []byte) error {
	_, err := unix.Write(h.fd, bericht)
	return err
}

func (h *hidraw) Schliessen() { unix.Close(h.fd) }
