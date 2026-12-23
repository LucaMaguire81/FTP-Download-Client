# Quality

This document describes the checks that run on every change and the known
limitations.

## Continuous integration

`.github/workflows/ci.yml` runs three jobs:

| Job | Tool | Scope |
| --- | --- | --- |
| Markdown lint | `markdownlint-cli2` | All Markdown files |
| Link check | `lychee` | All Markdown files |
| Build and tests | `cc` and `python3` | `tests/run_tests.sh` |

The build job runs `tests/run_tests.sh`, which builds `src/download.c` with
`-Wall -Wextra -Werror` and the address and undefined sanitizers, and then runs
the test suites. The script exits non-zero if the build fails or any case fails.

## Tests

`tests/run_tests.sh` runs two suites:

- **Exit-status tests**: the URL parsing and usage error paths, checked through
  the process exit status (1 for usage, 2 for a URL parse error, 3 for a DNS
  failure), with no network involved.
- **Integration tests** (`tests/mock_ftp_server.py`): a small FTP server that
  speaks enough of RFC 959 drives the client over the whole use case. The cases
  cover a small file, a binary file in a subdirectory, credentials, a multi-line
  greeting, a 1 MiB transfer and a rejected login.

Because the build uses `-Werror` and the sanitizers, a run also acts as a
compiler warning check and a memory-safety check.

## Repository hygiene

- The laboratory guide and the other course material are not published.
- The compiled executable (`download`), object files and any downloaded image
  files are ignored.
- The personal repository has a clean history and does not include any external
  repository's history.

## Known limitations

- The client supports IPv4 only, which is enough for the laboratory
  environment.
- Only passive mode is implemented, as the guide specifies; active mode, FTPS
  and proxies are out of scope.
- The integration tests use a mock server, because the real
  `ftp.netlab.fe.up.pt` server is not reachable from CI and needs credentials.
  The mock server covers the passive-mode path the client uses but not every
  FTP server behaviour.
- The two large captures (`exp6_tcp_transferencias.pcapng` and
  `exp6_tcp_final.pcapng`, about 35 MB together) are kept so the report's TCP
  figures can be reproduced; they make the repository heavier to clone.
- The `rcom` account on `ftp.netlab.fe.up.pt` is the shared demonstration account
  of the laboratory, not a private credential.
