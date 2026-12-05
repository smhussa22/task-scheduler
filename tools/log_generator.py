#!/usr/bin/env python3
"""

generates a fake web-server access log for a logmill.
the log fils are in combined log format w/ response time in secondsa t the end:

IP - - [dd/Mon/yyyy:HH:MM:SS -0500] "METHOD /path HTTP/1.1" STATUS BYTES "REFERRER" "USER-AGENT" LATENCY

"""

import argparse
import math
import random
import sys
import time
from datetime import datetime, timedelta, timezone

MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun",
          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]

USER_AGENTS = [
    ("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36", 40),
    ("Mozilla/5.0 (Macintosh; Intel Mac OS X 14_6) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.1 Safari/605.1.15", 20),
    ("Mozilla/5.0 (X11; Linux x86_64; rv:133.0) Gecko/20100101 Firefox/133.0", 10),
    ("Mozilla/5.0 (iPhone; CPU iPhone OS 18_1 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Mobile/15E148", 15),
    ("Mozilla/5.0 (compatible; Googlebot/2.1; +http://www.google.com/bot.html)", 6),
    ("Mozilla/5.0 (compatible; bingbot/2.0; +http://www.bing.com/bingbot.htm)", 3),
    ("python-requests/2.32.3", 4),
    ("curl/8.5.0", 2),
]

REFERRERS = [
    ("-", 50),
    ("https://www.google.com/", 25),
    ("https://example.com/", 15),
    ("https://news.ycombinator.com/", 3),
    ("https://www.reddit.com/", 4),
    ("https://t.co/", 3),
]

METHODS = [("GET", 88), ("POST", 9), ("PUT", 1), ("DELETE", 1), ("HEAD", 1)]

# status, weight in normal traffic
STATUS_NORMAL = [(200, 90), (304, 3), (404, 5), (301, 0.5), (403, 0.3), (500, 1.2)]
# during an outage burst, server errors dominate
STATUS_OUTAGE = [(200, 35), (404, 3), (500, 45), (502, 10), (503, 7)]

STATIC_PAGES = [
    ("/", 18), ("/login", 8), ("/logout", 2), ("/cart", 5), ("/checkout", 3),
    ("/search", 7), ("/api/v1/session", 6), ("/api/v1/cart", 4),
    ("/static/app.js", 10), ("/static/style.css", 9), ("/favicon.ico", 6),
    ("/robots.txt", 1),
]


def parse_size(s: str) -> int:
    s = s.strip().upper()
    mult = 1
    for suffix, m in (("K", 1024), ("M", 1024**2), ("G", 1024**3), ("T", 1024**4)):
        if s.endswith(suffix + "B"):
            s, mult = s[:-2], m
            break
        if s.endswith(suffix):
            s, mult = s[:-1], m
            break
    return int(float(s) * mult)


def cum(weighted):
    """Split [(value, weight), ...] into values and cumulative weights."""
    vals, cws, total = [], [], 0.0
    for v, w in weighted:
        total += w
        vals.append(v)
        cws.append(total)
    return vals, cws


def make_ips(rng, n):
    """n unique IPv4 addresses (documentation + private ranges + random)."""
    ips, seen = [], set()
    while len(ips) < n:
        ip = f"{rng.randint(1, 223)}.{rng.randint(0, 255)}.{rng.randint(0, 255)}.{rng.randint(1, 254)}"
        if ip not in seen:
            seen.add(ip)
            ips.append(ip)
    return ips


def zipf_cum_weights(n, s):
    """Cumulative Zipf weights: rank k gets weight 1/k^s."""
    total, out = 0.0, []
    for k in range(1, n + 1):
        total += 1.0 / (k ** s)
        out.append(total)
    return out


def fmt_ts(dt: datetime) -> str:
    return f"{dt.day:02d}/{MONTHS[dt.month - 1]}/{dt.year}:{dt.hour:02d}:{dt.minute:02d}:{dt.second:02d} -0500"


def main():
    ap = argparse.ArgumentParser(description="Generate a fake access log.")
    ap.add_argument("--size", default="100M", help="target size, e.g. 500K, 100M, 20G (default 100M)")
    ap.add_argument("--out", default="-", help="output path, or - for stdout (default -)")
    ap.add_argument("--seed", type=int, default=42, help="random seed (default 42)")
    ap.add_argument("--ips", type=int, default=200_000, help="number of distinct IPs (default 200000)")
    ap.add_argument("--start", default="2026-11-01", help="first day of traffic, YYYY-MM-DD")
    ap.add_argument("--rps", type=float, default=400.0, help="average requests per second (sets time span)")
    args = ap.parse_args()

    target = parse_size(args.size)
    rng = random.Random(args.seed)

    # --- vocabularies -------------------------------------------------------
    ips = make_ips(rng, args.ips)
    ip_cw = zipf_cum_weights(len(ips), 1.1)          # a few IPs dominate

    n_products = 50_000
    prod_cw = zipf_cum_weights(n_products, 1.0)      # popular products + long tail

    ua_vals, ua_cw = cum(USER_AGENTS)
    ref_vals, ref_cw = cum(REFERRERS)
    meth_vals, meth_cw = cum(METHODS)
    st_n_vals, st_n_cw = cum(STATUS_NORMAL)
    st_o_vals, st_o_cw = cum(STATUS_OUTAGE)
    page_vals, page_cw = cum(STATIC_PAGES)

    choices = rng.choices
    rnd = rng.random

    # --- time + "regimes" ---------------------------------------------------
    t = datetime.strptime(args.start, "%Y-%m-%d").replace(tzinfo=timezone(timedelta(hours=-5)))
    t_secs = 0.0
    base_gap = 1.0 / args.rps

    # Regimes switch every so many lines: normal, outage, heavy.
    regime = "normal"
    regime_left = 0

    out = sys.stdout if args.out == "-" else open(args.out, "w", buffering=1 << 20)
    written = 0
    lines = 0
    batch = []
    batch_bytes = 0
    t0 = time.time()
    last_report = t0

    try:
        while written < target:
            if regime_left <= 0:
                r = rnd()
                if r < 0.15:
                    regime, regime_left = "outage", rng.randint(2_000, 20_000)
                elif r < 0.40:
                    regime, regime_left = "heavy", rng.randint(10_000, 80_000)
                else:
                    regime, regime_left = "normal", rng.randint(20_000, 150_000)
            regime_left -= 1

            # day/night cycle: traffic ~3x higher mid-afternoon than at 4 am
            hour = t.hour + t.minute / 60.0
            load = 1.0 + 0.6 * math.sin((hour - 9.0) / 24.0 * 2 * math.pi)
            t_secs += rng.expovariate(1.0) * base_gap / load
            if t_secs >= 1.0:
                whole = int(t_secs)
                t += timedelta(seconds=whole)
                t_secs -= whole

            ip = choices(ips, cum_weights=ip_cw)[0]
            method = choices(meth_vals, cum_weights=meth_cw)[0]

            # URL
            if rnd() < 0.55:
                path = choices(page_vals, cum_weights=page_cw)[0]
                if path == "/search":
                    path = f"/search?q=item{rng.randint(1, 5000)}"
            else:
                pid = choices(range(1, n_products + 1), cum_weights=prod_cw)[0]
                path = f"/products/{pid}"
            if path.startswith("/static/") or path in ("/favicon.ico", "/robots.txt"):
                method = "GET"
            if regime == "heavy" and rnd() < 0.5:
                # long tracking-style query strings: more bytes to parse
                path += "?utm_source=newsletter&utm_campaign=" + "".join(
                    rng.choices("abcdefghijklmnopqrstuvwxyz0123456789", k=rng.randint(40, 160)))

            # status
            if regime == "outage":
                status = choices(st_o_vals, cum_weights=st_o_cw)[0]
            else:
                status = choices(st_n_vals, cum_weights=st_n_cw)[0]

            # bytes
            if status == 304 or method == "HEAD":
                nbytes = 0
            elif status >= 400:
                nbytes = rng.randint(150, 600)
            elif path.startswith("/static/"):
                nbytes = rng.randint(20_000, 400_000)
            else:
                nbytes = int(rng.lognormvariate(8.5, 0.8))  # ~5 KB typical

            # latency (seconds): lognormal body + rare very slow tail
            lat = rng.lognormvariate(-2.6, 0.6)             # ~75 ms median
            if regime == "heavy":
                lat *= 3
            if regime == "outage":
                lat *= 5
            if rnd() < 0.005:
                lat += rng.uniform(1.5, 5.0)

            ref = choices(ref_vals, cum_weights=ref_cw)[0]
            ua = choices(ua_vals, cum_weights=ua_cw)[0]

            line = (f'{ip} - - [{fmt_ts(t)}] "{method} {path} HTTP/1.1" {status} {nbytes} '
                    f'"{ref}" "{ua}" {lat:.3f}\n')
            batch.append(line)
            batch_bytes += len(line)
            lines += 1

            if batch_bytes >= (1 << 20):
                out.write("".join(batch))
                written += batch_bytes
                batch.clear()
                batch_bytes = 0
                now = time.time()
                if args.out != "-" and now - last_report > 2:
                    pct = 100.0 * written / target
                    rate = written / (now - t0) / (1 << 20)
                    print(f"\r{pct:5.1f}%  {written / (1 << 20):,.0f} MB  {rate:.1f} MB/s",
                          end="", file=sys.stderr, flush=True)
                    last_report = now

        if batch:
            out.write("".join(batch))
            written += batch_bytes
    except BrokenPipeError:
        # e.g. piped into `head`
        return
    finally:
        if out is not sys.stdout:
            out.close()

    if args.out != "-":
        secs = time.time() - t0
        print(f"\rwrote {lines:,} lines, {written / (1 << 20):,.1f} MB to {args.out} in {secs:.1f}s",
              file=sys.stderr)

if __name__ == "__main__":
    main()