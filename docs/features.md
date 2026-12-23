# Features

The project has two parts: a download application and a study of the network it
runs on.

## Part 1: the download application

A single use case with the RFC 1738 URL syntax:

```text
download ftp://[<user>[:<password>]@]<host>[:<port>]/<url-path>
```

It downloads exactly one file and saves it in the current working directory.

### URL handling

- The `ftp://` scheme is mandatory; the user and password default to
  `anonymous` and `anonymous@`, the port to 21 and the transfer type to binary.
- Percent escapes (`%XY`) are decoded, and the optional `;type=a` or `;type=i`
  parameter selects ASCII or binary; `;type=d` (a directory listing) is rejected
  because it is outside the use case.
- The host name is resolved with `gethostbyname` and the first IPv4 address is
  used.

### Passive FTP

- The control connection carries `USER`, `PASS`, `TYPE`, `CWD`, `PASV`, `RETR`
  and `QUIT`, with CRLF termination, and reads the three-digit replies.
- The data connection is opened by the client to the endpoint in the `227`
  reply (`h1.h2.h3.h4`, port `p1*256+p2`), which is what makes the client work
  behind NAT.
- The file is transferred in binary and the end of the file is detected when the
  server closes the data connection, after which the client reads the `226`
  reply.

### Robustness

- Replies are reassembled from the byte stream, so a reply split across TCP
  segments, or several replies in one segment, are handled.
- Multi-line replies (lines starting with `ddd-` and ending with `ddd`,
  followed by a space) are consumed as one reply.
- Writes are repeated until the whole buffer is sent and reads are retried on
  `EINTR`; `SIGPIPE` is ignored so a server that dies during a transfer produces
  an error message instead of a crash.
- Failures are reported with the phase that failed and a matching exit status
  (see the architecture document).

## Part 2: network configuration and analysis

The report documents six experiments, each with its configuration and the
packet-level results:

1. **Configure an IP network**: addresses on two hosts, then ARP and ICMP under
   the microscope (EtherType and IP Protocol values, frame length, loopback).
2. **Two bridges in a switch**: split the switch ports into two layer-2
   broadcast domains and show that a broadcast is confined to its domain.
3. **A router in Linux**: turn a host into a router, add routes and observe how
   IP addresses stay end to end while MAC addresses are rewritten at each hop.
4. **A commercial router and NAT**: static routes, the default route and
   masquerade on a MikroTik router, ICMP Redirect on a sub-optimal path, and why
   disabling NAT breaks the return path.
5. **DNS**: configure a resolver and observe the query/response exchanged over
   UDP port 53.
6. **TCP connections**: two TCP connections per transfer, the phases of a TCP
   connection, the ARQ mechanism (sequence and acknowledgement numbers, SACK)
   and congestion control (slow start, the sawtooth, the measured throughput of
   about 471 Mbit/s).

## The test harness

- **Exit-status tests** over the URL parsing and usage error paths.
- **Integration tests** against a mock FTP server that covers a small file,
  binary data in a subdirectory, credentials, a multi-line greeting, a 1 MiB
  transfer and a rejected login.
