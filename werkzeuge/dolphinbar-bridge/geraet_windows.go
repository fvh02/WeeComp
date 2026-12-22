package main

import (
	"errors"
	"strings"
	"sync"
	"time"

	"golang.org/x/sys/windows"
)

// GUID_DEVINTERFACE_HID
var hidKlasse = windows.GUID{Data1: 0x4d1e55b2, Data2: 0xf16f, Data3: 0x11cf,
	Data4: [8]byte{0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}}

// suchen: HID-Schnittstellen mit Nintendos Wiimote-Kennung (DolphinBar meldet 057e:0306)
func suchen() []string {
	l, err := windows.CM_Get_Device_Interface_List("", &hidKlasse, windows.CM_GET_DEVICE_INTERFACE_LIST_PRESENT)
	if err != nil {
		return nil
	}
	var out []string
	for _, p := range l {
		k := strings.ToLower(p)
		if strings.Contains(k, "vid_057e&pid_0306") || strings.Contains(k, "vid_057e&pid_0330") {
			out = append(out, p)
		}
	}
	return out
}

// hid: wie Dolphins IOWin.cpp – überlappende Ein-/Ausgabe, damit Lesen und Schreiben sich nicht blockieren
type hid struct {
	h         windows.Handle
	lesen     windows.Overlapped
	schreiben windows.Overlapped
	schreibMu sync.Mutex
}

func oeffnen(pfad string) (geraet, error) {
	p, err := windows.UTF16PtrFromString(pfad)
	if err != nil {
		return nil, err
	}
	h, err := windows.CreateFile(p, windows.GENERIC_READ|windows.GENERIC_WRITE,
		windows.FILE_SHARE_READ|windows.FILE_SHARE_WRITE, nil, windows.OPEN_EXISTING, windows.FILE_FLAG_OVERLAPPED, 0)
	if err != nil {
		return nil, err
	}
	g := &hid{h: h}
	if g.lesen.HEvent, err = windows.CreateEvent(nil, 0, 0, nil); err != nil {
		windows.CloseHandle(h)
		return nil, err
	}
	if g.schreiben.HEvent, err = windows.CreateEvent(nil, 0, 0, nil); err != nil {
		windows.CloseHandle(g.lesen.HEvent)
		windows.CloseHandle(h)
		return nil, err
	}
	return g, nil
}

// warten: auf überlappende Ein-/Ausgabe; nach Ablauf abbrechen (0 Bytes, kein Fehler)
func (g *hid) warten(o *windows.Overlapped, err error, warte time.Duration) (int, error) {
	if err != nil && err != windows.ERROR_IO_PENDING {
		return 0, err
	}
	ev, _ := windows.WaitForSingleObject(o.HEvent, uint32(warte/time.Millisecond))
	offen := ev != windows.WAIT_OBJECT_0
	if offen {
		windows.CancelIoEx(g.h, o)
	}
	var n uint32
	if err := windows.GetOverlappedResult(g.h, o, &n, offen); err != nil {
		if errors.Is(err, windows.ERROR_OPERATION_ABORTED) {
			return 0, nil
		}
		return 0, err
	}
	return int(n), nil
}

// Lesen: Windows liefert immer die volle Berichtslänge mit der Berichts-ID am Anfang
func (g *hid) Lesen(buf []byte, warte time.Duration) (int, error) {
	err := windows.ReadFile(g.h, buf, nil, &g.lesen)
	return g.warten(&g.lesen, err, warte)
}

// Schreiben: leere Plätze der DolphinBar melden ERROR_GEN_FAILURE
func (g *hid) Schreiben(bericht []byte) error {
	g.schreibMu.Lock()
	defer g.schreibMu.Unlock()
	err := windows.WriteFile(g.h, bericht, nil, &g.schreiben)
	n, err := g.warten(&g.schreiben, err, time.Second)
	if err == nil && n == 0 {
		return windows.ERROR_GEN_FAILURE
	}
	return err
}

func (g *hid) Schliessen() {
	windows.CancelIoEx(g.h, nil)
	windows.CloseHandle(g.h)
	windows.CloseHandle(g.lesen.HEvent)
	windows.CloseHandle(g.schreiben.HEvent)
}
