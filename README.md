# PDFAid

<p align="center">
  <img src="assets/icon.png" alt="PDFAid" width="96">
</p>

A lightweight, native desktop utility for inspecting PDFs, including ZUGFeRD and Factur-X e-invoices. All document processing takes place locally.

## Features

- PDF viewer with page navigation, zoom and rotation
- Embedded attachment inspection, preview and extraction
- PDF metadata and XMP property inspection
- Support for password-protected PDFs


## Documentation

- [English user guide](docs/PDFAid-User-Guide-EN.pdf)
- [Deutsches Benutzerhandbuch](docs/PDFAid-Benutzerhandbuch-DE.pdf)


## Build

#### Requirements
- CMake 4.4+
- C++23 compiler
- Node.js 22+
- npm


```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## 3rd Party Licenses & Acknowledgements

This project uses the following libraries:
- [saucer](https://github.com/saucer/saucer)
  - MIT Licensed
- [qpdf](https://github.com/qpdf/qpdf)
  - Apache-2.0 Licensed


## License

This project is licensed under a proprietary license which resembles Apache-2.0.<br>
Make sure to familiarize yourself with it before attempting any derivative or commercial use.
