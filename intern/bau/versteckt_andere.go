//go:build !windows

package bau

import "os/exec"

func versteckt(*exec.Cmd) {}
