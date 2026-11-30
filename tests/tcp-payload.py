"""Send or receive one locally generated payload on an IPv4 TCP socket."""
import argparse
import hashlib
import os
import socket
import time


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("recv", "send"))
    parser.add_argument("local")
    parser.add_argument("peer")
    parser.add_argument("port", type=int)
    parser.add_argument("--bytes", dest="size", type=int, default=1024 * 1024)
    parser.add_argument("--timeout", type=float, default=45.0)
    args = parser.parse_args()

    size = args.size
    with socket.socket() as sock:
        sock.settimeout(args.timeout)
        if args.mode == "recv":
            sock.bind((args.local, args.port))
            sock.listen(1)
            print("ready", *sock.getsockname(), flush=True)
            conn, addr = sock.accept()
            with conn:
                if args.peer != "any" and addr[0] != args.peer:
                    raise ValueError(f"unexpected peer {addr}")
                conn.settimeout(args.timeout)
                start = time.monotonic()
                digest = hashlib.sha256()
                count = 0
                while block := conn.recv(65536):
                    count += len(block)
                    if count > size:
                        raise ValueError(f"excess payload: {count} > {size}")
                    digest.update(block)
                if count != size:
                    raise ValueError(f"short payload: {count} != {size}")
                result = digest.hexdigest()
                conn.sendall(bytes.fromhex(result))
        else:
            payload = os.urandom(size)
            result = hashlib.sha256(payload).hexdigest()
            sock.bind((args.local, 0))
            sock.connect((args.peer, args.port))
            start = time.monotonic()
            sock.sendall(payload)
            sock.shutdown(socket.SHUT_WR)
            with sock.makefile("rb") as ack:
                if ack.read(33) != bytes.fromhex(result):
                    raise ValueError("receiver SHA-256 mismatch")
        elapsed = max(time.monotonic() - start, 1e-6)
        mbps = (size * 8.0) / (elapsed * 1e6)
        print(
            f"{args.mode} local={args.local} peer={args.peer} port={args.port} "
            f"bytes={size} sha256={result} seconds={elapsed:.3f} mbps={mbps:.2f}"
        )


if __name__ == "__main__":
    main()
