# Contributions

This is a group project: the second laboratory of the RCOM course at FEUP,
2026/2027, Group 6, by four students.

## Team

| Name | Student number |
| --- | --- |
| Lucas Almeida e Silva Tavares | up202407709 |
| Pedro Mestre Ribeiro | up202400103 |
| Pedro Pombo de Carvalho Pinto Ribeiro | up202406919 |
| Gustavo Neto Pinho | up202407098 |

## What the team wrote

- **`src/download.c`**, the download application: the URL parser, the FTP
  protocol helpers, the control and data connections, and the driver with the
  phase-based error reporting.
- **`report/report.tex`**, the laboratory report, and the figures in
  `report/figures/`.
- **The packet captures** in `captures/`, taken during the laboratory classes,
  and the analysis of the TCP data connection that produced the throughput and
  time-sequence figures.

## What comes from elsewhere

- **The laboratory guide** ("Lab 2: Computer Networks", v7.2) and the example
  programs `getip.c` and `clientTCP.c` come from the RCOM course at FEUP (Manuel
  Ricardo, Filipe B. Teixeira, Eduardo Nuno Almeida).
- **Beej's Guide to Network Programming** and the referenced RFCs (959, 1738,
  793, 791, 826, 792).

## What this repository adds

Beyond the course deliverable, this repository adds a reproducible test harness
(a mock FTP server plus exit-status tests) so the application can be built and
checked without the lab server, English documentation, and continuous
integration that builds with warnings as errors and the sanitizers and runs the
whole harness on every change.
