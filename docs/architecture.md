# Architecture

The repository has three parts: the download application, its test harness, and
the laboratory report with the packet captures that back it.

## Repository layout

```text
FTP-Download-Client/
├── src/download.c        # the application (Part 1)
├── tests/
│   ├── run_tests.sh      # builds and runs every suite
│   └── mock_ftp_server.py# a small FTP server used for the integration tests
├── report/
│   ├── report.tex        # LaTeX source of the report
│   ├── report.pdf        # the delivered report
│   └── figures/          # figures included in the report
├── captures/             # Wireshark captures backing the report
├── docs/                 # English documentation
└── Makefile
```

## The application

`download.c` implements a single use case: `download ftp://...` connects to an
FTP server, logs in, enters passive mode, retrieves one file and stores it in the
current working directory. The code is organised in four layers.

- **URL parsing** (`parse_url`, `percent_decode`, `hexval`): splits an RFC 1738
  `ftp://` URL into user, password, host, port, path and transfer type, applying
  the RFC defaults (`anonymous`, `anonymous@`, port 21, binary).
- **Protocol helpers** (`write_all`, `read_line`, `ftp_cmd`, `ftp_reply`): send
  CRLF-terminated commands and reassemble three-digit replies from the byte
  stream, including multi-line replies.
- **Networking** (`try_connect`, `gethostbyname`): resolve the host name and
  open the two TCP connections that FTP requires, the control connection and,
  per transfer, the passive data connection.
- **Driver** (`main`): runs the phases in a fixed order and reports the first
  one that fails.

### Phases and exit status

Every failure is reported with the phase that failed, and the exit status
encodes that phase, which is what the laboratory guide asks for ("success (file
saved in CWD) or un-success (indicating failing phase)").

| Exit | Failing phase | Exit | Failing phase |
| --- | --- | --- | --- |
| 1 | usage error | 7 | passive mode (`PASV` / 227 reply) |
| 2 | URL parsing (RFC 1738) | 8 | data connection |
| 3 | DNS resolution | 9 | file request (`RETR`) |
| 4 | socket creation | 10 | data transfer |
| 5 | control connection | 11 | file save |
| 6 | login | 0 | success |

### The two connections

FTP uses two independent TCP connections. The control connection carries
CRLF-terminated commands and replies to server port 21. The data connection is
opened by the client to the address and port announced in the `227` reply to
`PASV`, and exists only for one transfer. Because the client opens the data
connection, it works behind NAT, which is why passive mode was chosen.

## The test harness

The laboratory only provides the real `ftp.netlab.fe.up.pt` server, which is not
reachable from CI and needs credentials. To test the client reproducibly, the
harness uses a purpose-built server.

- **Exit-status tests** (`tests/run_tests.sh`) check the URL parsing and usage
  error paths through the exit status, without any network.
- **Integration tests** (`tests/mock_ftp_server.py`) start a small server that
  speaks enough of RFC 959 (greeting, `USER`/`PASS`, `TYPE`, `CWD`, `PASV`,
  `RETR`, `QUIT`) and run the client over the whole use case: a small file, a
  binary file in a subdirectory, credentials, a multi-line greeting, a 1 MiB
  transfer and a rejected login.

The build in the tests uses `-Wall -Wextra -Werror` and the address and
undefined sanitizers, so a run also checks for compiler warnings and memory
errors.

## The report

`report/report.tex` builds `report/report.pdf`, which documents both parts of
the laboratory: the architecture of the application, a successful download, and
experiments 1 to 6 of Part 2 with their configuration, packet-level results and
answers to the guide questions. The captures in `captures/` are the raw
Wireshark logs referenced by the report.
