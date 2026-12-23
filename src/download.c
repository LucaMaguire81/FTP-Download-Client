// RCOM 2026/2027
//
// Lab 2, Part 1: FTP download client, passive mode (RFC 959), URL syntax (RFC 1738)
//
// usage: download [-q] ftp://[<user>[:<password>]@]<host>[:<port>]/<url-path>
//
// Two TCP connections, as the protocol requires: control (client -> server:21,
// CRLF-terminated commands and replies) and one data connection per transfer,
// opened by the client to the port announced in the 227 reply (passive mode,
// so the client works behind NAT)
//
// Exit status: 0 success; 2..11 the failing phase (parse, DNS, socket, control
// connection, login, passive, data connection, file request, transfer, save);
// 1 usage error
//
// Build: gcc -Wall -Wextra -O2 -o download download.c

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define FTP_PORT     21                  // RFC 959 control connection
#define URL_MAX      2048
#define HOST_MAX     256
#define USER_MAX     128
#define PASS_MAX     128
#define PATH_MAX_LEN 1024
#define LINE_MAX_LEN 4096
#define IO_BUF       8192
#define MAX_DIRS     64
#define PROGRESS_STEP (4u * 1024 * 1024) // report every 4 MiB

enum phase {
    PH_PARSE = 0,
    PH_DNS,
    PH_SOCKET,
    PH_CONNECT,
    PH_LOGIN,
    PH_PASSIVE,
    PH_DATA,
    PH_RETR,
    PH_TRANSFER,
    PH_SAVE
};

static const char *const phase_name[] = {
    "URL parse",
    "DNS resolution",
    "socket creation",
    "control connection",
    "login",
    "passive mode",
    "data connection",
    "file request",
    "transfer",
    "file save"
};

static int quiet = 0;

// Print the failing phase and exit; 2 + phase gives each phase its own status
static _Noreturn void die(enum phase ph, const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "download: %s failed: ", phase_name[ph]);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(2 + (int)ph);
}

// Fields parsed from the URL
struct url {
    char     user[USER_MAX];
    char     pass[PASS_MAX];
    char     host[HOST_MAX];
    char     path[PATH_MAX_LEN];
    char     type;      // 'I' binary (default) or 'A' ASCII
    uint16_t port;
};

// Value of one hexadecimal digit character (0-9, a-f, A-F)
static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

// Decode %XY escapes into characters (RFC 1738)
static void percent_decode(const char *in, char *out, size_t cap)
{
    size_t o = 0;

    for (size_t i = 0; in[i] != '\0' && o + 1 < cap; i++) {
        if (in[i] == '%' && isxdigit((unsigned char)in[i + 1]) &&
            isxdigit((unsigned char)in[i + 2])) {
            out[o++] = (char)(hexval((unsigned char)in[i + 1]) * 16 +
                              hexval((unsigned char)in[i + 2]));
            i += 2;
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = '\0';
}

// Parse ftp://[user[:password]@]host[:port]/url-path into u, applying the
// RFC 1738 defaults (anonymous, anonymous@, port 21, binary); exits on a
// malformed URL
static void parse_url(const char *s, struct url *u)
{
    memset(u, 0, sizeof *u);
    u->port = FTP_PORT;
    u->type = 'I';                                  // binary by default
    snprintf(u->user, sizeof u->user, "anonymous");  // RFC 1738 defaults
    snprintf(u->pass, sizeof u->pass, "anonymous@");

    if (strncasecmp(s, "ftp://", 6) != 0)
        die(PH_PARSE, "not an ftp:// URL: \"%s\"", s);

    const char *rest = s + 6;
    const char *slash = strchr(rest, '/');
    if (slash == NULL)
        die(PH_PARSE, "URL has no path, there is no file to download");
    if (slash == rest)
        die(PH_PARSE, "URL has no host");

    // authority = [user[:pass]@]host[:port]
    char authority[HOST_MAX * 2];
    if ((size_t)(slash - rest) >= sizeof authority)
        die(PH_PARSE, "URL authority is too long");
    memcpy(authority, rest, (size_t)(slash - rest));
    authority[slash - rest] = '\0';

    char *hostport = authority;
    char *at = strrchr(authority, '@');
    if (at != NULL) {
        char decoded[USER_MAX];

        *at = '\0';
        hostport = at + 1;

        char *colon = strchr(authority, ':');
        if (colon != NULL) {
            *colon = '\0';
            percent_decode(colon + 1, decoded, sizeof decoded);
            snprintf(u->pass, sizeof u->pass, "%s", decoded);
        }
        percent_decode(authority, decoded, sizeof decoded);
        if (decoded[0] != '\0')
            snprintf(u->user, sizeof u->user, "%s", decoded);
    }

    char *colon = strrchr(hostport, ':');
    if (colon != NULL) {
        char *end = NULL;
        long p;

        *colon = '\0';
        errno = 0;
        p = strtol(colon + 1, &end, 10);
        if (errno != 0 || end == colon + 1 || *end != '\0' || p <= 0 || p > 65535)
            die(PH_PARSE, "invalid port \"%s\"", colon + 1);
        u->port = (uint16_t)p;
    }
    if (hostport[0] == '\0')
        die(PH_PARSE, "URL has no host");

    if (strlen(hostport) >= sizeof u->host)
        die(PH_PARSE, "host name is too long");
    memcpy(u->host, hostport, strlen(hostport) + 1);

    // Optional RFC 1738 ";type=a|i" parameter; 'd' (a listing) is out of scope
    char raw[PATH_MAX_LEN];
    snprintf(raw, sizeof raw, "%s", slash + 1);

    char *semi = strchr(raw, ';');
    if (semi != NULL) {
        if (strncmp(semi, ";type=", 6) == 0 && semi[6] != '\0') {
            char t = (char)tolower((unsigned char)semi[6]);

            if (t == 'a')      u->type = 'A';
            else if (t == 'i') u->type = 'I';
            else if (t == 'd')
                die(PH_PARSE, "URL asks for a directory listing (;type=d); "
                              "this client transfers a single file");
            else
                die(PH_PARSE, "unknown ;type= parameter");
        }
        *semi = '\0';
    }

    percent_decode(raw, u->path, sizeof u->path);
    if (u->path[0] == '\0')
        die(PH_PARSE, "URL path is empty");
}

// write() may accept fewer bytes than requested; loop until the whole buffer
// is sent
static void write_all(int fd, const char *buf, size_t len, enum phase ph)
{
    size_t off = 0;

    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            die(ph, "write(): %s", strerror(errno));
        }
        off += (size_t)n;
    }
}

// Send one command line, terminated by CRLF (RFC 959)
static void ftp_cmd(int fd, enum phase ph, const char *fmt, ...)
{
    char buf[URL_MAX + 64];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof buf)
        die(ph, "command is too long");

    if (!quiet)
        printf("> %s\n", buf);

    write_all(fd, buf, (size_t)n, ph);
    write_all(fd, "\r\n", 2, ph);
}

// Read one CRLF-terminated line; \r is dropped, the line is NUL-terminated
static size_t read_line(int fd, char *line, size_t cap, enum phase ph)
{
    size_t len = 0;

    for (;;) {
        char c;
        ssize_t n = read(fd, &c, 1);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            die(ph, "read(): %s", strerror(errno));
        }
        if (n == 0)
            die(ph, "connection closed by the server");
        if (c == '\n')
            break;
        if (c == '\r')
            continue;
        if (len + 1 < cap)
            line[len++] = c;
    }
    line[len] = '\0';
    return len;
}

// Append s at *used in dst (capacity cap); drop what does not fit, the text is
// display-only
static void append(char *dst, size_t cap, size_t *used, const char *s)
{
    size_t n = strlen(s);

    if (!cap || *used + n + 1 >= cap)
        return;                                     // display only: truncate
    memcpy(dst + *used, s, n);
    *used += n;
    dst[*used] = '\0';
}

// Read one complete reply and return its 3-digit code; a multi-line reply
// starts "ddd-" and ends at "ddd " (RFC 959); lines are reassembled from the
// byte stream, which may split or coalesce them arbitrarily
static int ftp_reply(int fd, char *msg, size_t cap, enum phase ph)
{
    char line[LINE_MAX_LEN];
    char code_str[4];
    size_t used = 0;
    int code = -1;
    int more = 0;

    if (cap)
        msg[0] = '\0';

    while (code < 0 || more) {
        size_t len = read_line(fd, line, sizeof line, ph);

        if (len < 3)
            continue;                               // keep-alive / empty line

        if (code < 0) {
            if (!isdigit((unsigned char)line[0]) || !isdigit((unsigned char)line[1]) ||
                !isdigit((unsigned char)line[2]))
                die(ph, "malformed FTP reply: \"%s\"", line);

            code = (line[0] - '0') * 100 + (line[1] - '0') * 10 + (line[2] - '0');
            code_str[0] = (char)('0' + (code / 100) % 10);
            code_str[1] = (char)('0' + (code / 10) % 10);
            code_str[2] = (char)('0' + code % 10);
            code_str[3] = '\0';
            more = (len > 3 && line[3] == '-');
            append(msg, cap, &used, len > 3 ? line + 4 : "");
        } else {
            if (strncmp(line, code_str, 3) == 0 && (len == 3 || line[3] == ' '))
                more = 0;
            append(msg, cap, &used, len > 3 ? line + 4 : "");
        }
        if (more)
            append(msg, cap, &used, "\n");
    }

    if (!quiet)
        printf("< %d %s\n", code, msg);
    return code;
}

// socket() + connect(); returns a connected socket, or -1 with errno set
// (the caller decides whether that is fatal)
static int try_connect(struct in_addr addr, uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;

    if (fd < 0)
        die(PH_SOCKET, "socket(): %s", strerror(errno));

    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port   = htons(port);                    // network byte order
    sa.sin_addr   = addr;

    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int saved = errno;

        close(fd);
        errno = saved;
        return -1;
    }
    return fd;
}

// Print the usage text (exit status 1)
static void usage(void)
{
    fprintf(stderr,
        "usage: download [-q] ftp://[<user>[:<password>]@]<host>[:<port>]/<url-path>\n"
        "\n"
        "  Downloads one file with FTP (RFC 959) in passive mode, using the URL\n"
        "  syntax of RFC 1738, and saves it in the current directory.\n"
        "  Defaults: user \"anonymous\", password \"anonymous@\", port 21, binary (TYPE I).\n"
        "\n"
        "    ./download ftp://rcom:rcom@ftp.netlab.fe.up.pt/pub/teste.txt\n"
        "    ./download ftp://ftp.up.pt/pub/archlinux/archive/iso/arch-0.8-base-i686.iso\n"
        "\n"
        "  -q  quiet: print nothing but errors.\n"
        "  Exit status: 0 success, 2..11 the failing phase, 1 usage error.\n");
}

// Entry point: parse the URL, then run the single use case: connect, login,
// passive, fetch the file, save it in the current working directory
int main(int argc, char **argv)
{
    const char *urlstr = NULL;
    struct url u;
    struct hostent *he;
    struct in_addr server_ip;
    struct in_addr data_ip;
    uint16_t data_port = 0;
    int ctrl = -1;
    int data = -1;
    char msg[LINE_MAX_LEN];
    int code;
    unsigned long long total = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0) {
            quiet = 1;
        } else if (urlstr == NULL) {
            urlstr = argv[i];
        } else {
            usage();
            return 1;
        }
    }
    if (urlstr == NULL) {
        usage();
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);       // a dead server must not kill us

    parse_url(urlstr, &u);

    // DNS resolution
    he = gethostbyname(u.host);
    if (he == NULL)
        die(PH_DNS, "gethostbyname(\"%s\"): %s", u.host, hstrerror(h_errno));
    if (he->h_addrtype != AF_INET || he->h_length != (int)sizeof server_ip)
        die(PH_DNS, "\"%s\" is not an IPv4 host", u.host);
    memcpy(&server_ip, he->h_addr_list[0], sizeof server_ip);

    // Control connection
    ctrl = try_connect(server_ip, u.port);
    if (ctrl < 0)
        die(PH_CONNECT, "cannot connect to %s:%u: %s",
            inet_ntoa(server_ip), (unsigned)u.port, strerror(errno));

    code = ftp_reply(ctrl, msg, sizeof msg, PH_CONNECT);  // 220 service ready
    if (code != 220)
        die(PH_CONNECT, "unexpected greeting: %d %s", code, msg);

    // Login
    ftp_cmd(ctrl, PH_LOGIN, "USER %s", u.user);
    code = ftp_reply(ctrl, msg, sizeof msg, PH_LOGIN);
    if (code == 331) {  // password required; anonymous servers may reply 230 instead
        ftp_cmd(ctrl, PH_LOGIN, "PASS %s", u.pass);
        code = ftp_reply(ctrl, msg, sizeof msg, PH_LOGIN);
    }
    if (code != 230)
        die(PH_LOGIN, "login refused: %d %s", code, msg);

    ftp_cmd(ctrl, PH_LOGIN, "TYPE %c", u.type);
    code = ftp_reply(ctrl, msg, sizeof msg, PH_LOGIN);
    if (code != 200)
        die(PH_LOGIN, "TYPE: server answered %d %s", code, msg);

    // Change directory
    {
        char pathcopy[PATH_MAX_LEN];
        char *comp[MAX_DIRS];
        int ncomp = 0;
        const char *local;

        snprintf(pathcopy, sizeof pathcopy, "%s", u.path);
        for (char *p = strtok(pathcopy, "/"); p != NULL; p = strtok(NULL, "/"))
            if (ncomp < MAX_DIRS)
                comp[ncomp++] = p;

        if (ncomp == 0)
            die(PH_PARSE, "URL path names no file");

        local = comp[ncomp - 1];

        // a leading '/' means an absolute path (RFC 1738): start at the
        // server root, since CWD with a relative name is resolved from the
        // directory the login left us in (the user's home)
        if (u.path[0] == '/') {
            ftp_cmd(ctrl, PH_RETR, "CWD /");
            if (ftp_reply(ctrl, msg, sizeof msg, PH_RETR) != 250)
                die(PH_RETR, "cannot CWD to \"/\": %s", msg);
        }

        // every component but the last is a directory: CWD into it
        for (int i = 0; i < ncomp - 1; i++) {
            ftp_cmd(ctrl, PH_RETR, "CWD %s", comp[i]);
            if (ftp_reply(ctrl, msg, sizeof msg, PH_RETR) != 250)
                die(PH_RETR, "cannot CWD to \"%s\": %s", comp[i], msg);
        }

        // Passive mode
        {
            int h1, h2, h3, h4, p1, p2;
            char announced[32];

            ftp_cmd(ctrl, PH_PASSIVE, "PASV");
            code = ftp_reply(ctrl, msg, sizeof msg, PH_PASSIVE);
            if (code != 227)
                die(PH_PASSIVE, "PASV refused: %d %s", code, msg);

            {
                const char *par = strchr(msg, '(');

                if (par == NULL ||
                    sscanf(par, "(%d,%d,%d,%d,%d,%d)", &h1, &h2, &h3, &h4, &p1, &p2) != 6)
                    die(PH_PASSIVE, "cannot parse the 227 reply: %s", msg);
            }
            if (p1 < 0 || p1 > 255 || p2 < 0 || p2 > 255)
                die(PH_PASSIVE, "invalid port in the 227 reply: %d,%d", p1, p2);

            snprintf(announced, sizeof announced, "%d.%d.%d.%d", h1, h2, h3, h4);
            if (inet_aton(announced, &data_ip) == 0)
                die(PH_PASSIVE, "invalid address in the 227 reply: %s", announced);

            data_port = (uint16_t)(p1 * 256 + p2);   // port = p1*256 + p2 (RFC 959)
            if (!quiet)
                printf("  passive data endpoint %s:%u\n", announced, (unsigned)data_port);
        }

        // Data connection
        data = try_connect(data_ip, data_port);
        if (data < 0)
            die(PH_DATA, "cannot connect to %s:%u: %s",
                inet_ntoa(data_ip), (unsigned)data_port, strerror(errno));

        // File request
        ftp_cmd(ctrl, PH_RETR, "RETR %s", local);
        code = ftp_reply(ctrl, msg, sizeof msg, PH_RETR);
        if (code != 150 && code != 125)
            die(PH_RETR, "RETR \"%s\" refused: %d %s", local, code, msg);

        // Transfer
        {
            FILE *f = fopen(local, "wb");            // saved in the current working directory

            if (f == NULL)
                die(PH_SAVE, "cannot create \"%s\": %s", local, strerror(errno));

            for (;;) {
                char buf[IO_BUF];
                ssize_t n = read(data, buf, sizeof buf);

                if (n < 0) {
                    if (errno == EINTR)
                        continue;
                    fclose(f);
                    close(data);
                    die(PH_TRANSFER, "read() on the data connection: %s", strerror(errno));
                }
                if (n == 0)
                    break;  // server closed the data connection: end of file

                if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
                    fclose(f);
                    close(data);
                    die(PH_SAVE, "write to \"%s\": %s", local, strerror(errno));
                }

                if (!quiet && (total / PROGRESS_STEP) != ((total + (unsigned long long)n) / PROGRESS_STEP))
                    fprintf(stderr, "\r  %llu MiB", (total + (unsigned long long)n) >> 20);
                total += (unsigned long long)n;
            }

            if (fclose(f) != 0)
                die(PH_SAVE, "closing \"%s\": %s", local, strerror(errno));
            close(data);
            data = -1;
        }

        // 226 arrives on the control connection, after the data connection closes
        code = ftp_reply(ctrl, msg, sizeof msg, PH_TRANSFER);
        if (code != 226 && code != 250)
            die(PH_TRANSFER, "transfer not confirmed: %d %s", code, msg);

        ftp_cmd(ctrl, PH_TRANSFER, "QUIT");
        ftp_reply(ctrl, msg, sizeof msg, PH_TRANSFER);  // 221, not fatal
        close(ctrl);

        if (!quiet && total >= PROGRESS_STEP)
            fputc('\n', stderr);
        if (!quiet)
            printf("saved \"%s\" (%llu bytes) from %s:%u\n",
                   local, total, u.host, (unsigned)u.port);
    }

    return 0;
}
