package main

import (
	"fmt"
	"net/http"

	"github.com/otiai10/gosseract/v2"
)

func mainPage(res http.ResponseWriter, req *http.Request) {
	res.Write([]byte("Привет!"))
}

func apiPage(res http.ResponseWriter, req *http.Request) {
	res.Write([]byte("Это страница /api."))
}

func main() {
	client := gosseract.NewClient()
	defer client.Close()
	client.SetLanguage("jpn", "eng")
	client.SetImage("./map.png")
	text, _ := client.Text()
	fmt.Println(text)
	mux := http.NewServeMux()
	mux.HandleFunc(`/api/`, apiPage)
	mux.HandleFunc(`/`, mainPage)

	err := http.ListenAndServe(`:8080`, mux)
	if err != nil {
		panic(err)
	}
}
