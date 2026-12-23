# FTP Download Client

[![CI](https://github.com/LucaMaguire81/FTP-Download-Client/actions/workflows/ci.yml/badge.svg)](https://github.com/LucaMaguire81/FTP-Download-Client/actions/workflows/ci.yml)

A minimal FTP client in C: it downloads one file from an `ftp://` URL following
RFC 959 (FTP, passive mode) and RFC 1738 (URL syntax), for the second laboratory
of the Computer Networks (RCOM) course at FEUP. The repository also contains the
laboratory report and the packet captures behind it.

## Sample output

![The client downloading a file over FTP](img/hero.png)

The command `./download ftp://rcom:rcom@ftp.netlab.fe.up.pt/ftp/pub/teste.txt`
opens the control connection, logs in, enters passive mode, opens the data
connection announced in the `227` reply, retrieves the file and saves it in the
current working directory. `>` marks the commands sent and `<` the replies
received.

The same run captured with Wireshark, showing the two TCP connections:

![Wireshark capture of the download](report/figures/fig_ftp.png)

## Features

- **One use case**: `download ftp://[<user>[:<password>]@]<host>[:<port>]/<url-path>`
  retrieves a single file and saves it in the current directory.
- **RFC 1738 URL parsing**: the `ftp://` scheme, an optional user and password
  (defaults `anonymous` and `anonymous@`), host and port (default 21),
  percent-decoding, and the `;type=a` / `;type=i` parameter; `;type=d` is
  rejected.
- **Passive mode**: the data connection is opened by the client to the endpoint
  in the `227` reply, so the client works behind NAT.
- **Robust protocol handling**: replies are reassembled from the byte stream,
  multi-line replies are consumed as one, writes are repeated until complete,
  reads are retried on `EINTR`, and `SIGPIPE` is ignored.
- **Phase-based errors**: every failure is reported together with the phase that
  failed, and the exit status encodes that phase (1 usage, 2 to 11 the phase).

## Tech stack

- C (C11, built with `gcc` or `clang`) and the Berkeley sockets API.
- Python 3 for the mock FTP server used by the tests.
- The laboratory report is written in LaTeX.

## How to run

```bash
make
./download ftp://rcom:rcom@ftp.netlab.fe.up.pt/ftp/pub/teste.txt
```

The file is saved in the current working directory. Add `-q` for a quiet run
that prints nothing but errors. The binary exits 0 on success, 1 on a usage
error, and 2 to 11 to identify the failing phase.

## Tests

The tests build the client with `-Wall -Wextra -Werror` and the address and
undefined sanitizers, then run two suites:

```bash
make test
```

- **Exit-status tests** cover the URL parsing and usage error paths (usage,
  parse errors, DNS failure) without any network.
- **Integration tests** run the client against a small mock FTP server
  (`tests/mock_ftp_server.py`) over the whole use case: a small file, binary data
  in a subdirectory, credentials, a multi-line greeting, a 1 MiB transfer and a
  rejected login.

The mock server is needed because `ftp.netlab.fe.up.pt` is not reachable from CI
and needs credentials; it speaks enough of RFC 959 (greeting, `USER`/`PASS`,
`TYPE`, `CWD`, `PASV`, `RETR`, `QUIT`) to drive the client.

## Project structure

```text
FTP-Download-Client/
├── src/download.c         # the application (Part 1)
├── tests/
│   ├── run_tests.sh       # builds and runs every suite
│   └── mock_ftp_server.py # a small FTP server for the integration tests
├── report/
│   ├── report.tex         # LaTeX source of the report
│   ├── report.pdf         # the delivered report
│   └── figures/           # figures used in the report
├── captures/              # Wireshark captures backing the report
├── docs/                  # English documentation
├── img/                   # images for this README
└── Makefile
```

## Part 2: the network analysis

The report also documents the configuration and study of the network the client
runs on, in six experiments: an IP network with ARP and ICMP, two bridges in a
switch, a Linux router, a commercial router with NAT and ICMP redirect, DNS, and
the TCP connections opened by the application. The throughput of the data
connection during a large transfer is analysed in the report:

![Throughput of the TCP data connection](report/figures/fig_throughput.png)

The full analysis, the configuration commands and the answers to the guide
questions are in [report/report.pdf](report/report.pdf), with the raw captures in
`captures/`.

## Design decisions and trade-offs

- **Passive mode only.** The guide specifies it, and it is what lets the client
  work behind NAT: the data connection is opened by the client, so no inbound
  connection to the client is needed.
- **Phase-based exit status.** Instead of a single error code, the status
  encodes the first phase that failed (2 to 11). This makes a failed run easy to
  diagnose and is what the guide asks for.
- **IPv4 only.** The laboratory network is IPv4, so the client uses
  `gethostbyname` and `struct in_addr` and does not handle IPv6.
- **Byte-stream reassembly.** FTP replies are read line by line from the TCP
  stream, so a reply split across segments, or several replies in one segment,
  are handled correctly; this is also why multi-line replies work.
- **`_Noreturn` on the error helper.** The `die` function never returns; telling
  the compiler so keeps the build warning-free under `-Wall -Wextra -Werror`.
- **A mock server for tests.** Testing against the real server is not possible
  in CI, so a small purpose-built server covers the passive-mode path
  deterministically.

The main trade-off is that the mock server does not reproduce every behaviour of
a real FTP server, so it is a complement to, not a replacement for, a run against
`ftp.netlab.fe.up.pt`.

## What I learned

Designing an application protocol client end to end: name resolution, the
Berkeley sockets API, the two-connection structure of FTP and passive mode, and
the small details that separate a working client from a broken one (CRLF
termination, multi-line replies, partial reads and writes, and the endpoint
announced in the `227` reply). Part 2 made the network mechanisms visible at
packet level: ARP resolution, MAC rewriting at each hop against end-to-end IP,
bridging and broadcast domains, NAT and ICMP redirect, DNS, and how TCP combines
ARQ with congestion control.

## Team

Computer Networks (RCOM), 2026/2027, Group 6:

- Lucas Almeida e Silva Tavares, `up202407709`
- Pedro Mestre Ribeiro, `up202400103`
- Pedro Pombo de Carvalho Pinto Ribeiro, `up202406919`
- Gustavo Neto Pinho, `up202407098`

## Attribution

- The laboratory guide and the example programs (`getip.c`, `clientTCP.c`) come
  from the **RCOM course at FEUP** (Manuel Ricardo, Filipe B. Teixeira, Eduardo
  Nuno Almeida).
- The reference documents are RFC 959, RFC 1738, RFC 793, RFC 791, RFC 826 and
  RFC 792, and **Beej's Guide to Network Programming**.

The application (`src/download.c`), the report and its analysis are the team's
own work. The `rcom` account on `ftp.netlab.fe.up.pt` is the shared
demonstration account of the laboratory.

## License

Released under the MIT License. See [LICENSE](LICENSE). The course material and
the reference documents remain under their own terms.

## Documentation

- [Architecture](docs/architecture.md): the application layers, the phases and
  the test harness.
- [Features](docs/features.md): the client contract and the six experiments.
- [Contributions](docs/my-contributions.md): the team and what the author wrote.
- [Quality](docs/quality.md): the checks that run on every change.
