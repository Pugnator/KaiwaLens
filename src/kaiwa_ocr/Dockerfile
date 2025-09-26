FROM golang:latest

RUN apt-get update -qq
RUN apt-get install -y -qq libtesseract-dev libleptonica-dev

ENV TESSDATA_PREFIX=/usr/share/tesseract-ocr/4.00/tessdata/

RUN apt-get install -y -qq tesseract-ocr-jpn tesseract-ocr-eng

WORKDIR /app

COPY . .

RUN go mod download

RUN go build -o kaiwa ./cmd

EXPOSE 8080

CMD ["./kaiwa"]
