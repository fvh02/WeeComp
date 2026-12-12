package main

import (
	webview2 "github.com/jchv/go-webview2"
)

func fensterOeffnen(url string) {
	w := webview2.NewWithOptions(webview2.WebViewOptions{
		AutoFocus: true,
		WindowOptions: webview2.WindowOptions{Title: "WeeComp", Width: 1200, Height: 780, IconId: 1, Center: true},
	})
	if w == nil {
		return
	}
	defer w.Destroy()
	w.SetSize(1200, 780, webview2.HintNone)
	w.Navigate(url)
	w.Run()
}
