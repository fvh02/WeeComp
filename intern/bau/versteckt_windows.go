package bau

import (
	"os/exec"
	"syscall"
)

// versteckt: kein Konsolenfenster für Unterprozesse
func versteckt(c *exec.Cmd) {
	c.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000}
}
