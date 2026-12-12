package main

import webview "github.com/webview/webview_go"

func fensterOeffnen(url string) {
	w := webview.New(false)
	defer w.Destroy()
	w.SetTitle("WeeComp")
	w.SetSize(1200, 780, webview.HintNone)
	w.Navigate(url)
	w.Run()
}
