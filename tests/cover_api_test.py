"""Verify normalized PNG storage and access on isolated loopback port 8081."""

from pathlib import Path
import socket
from struct import pack
from tempfile import TemporaryDirectory
from zlib import compress, crc32

from catalog_api_test import CatalogTest
from order_api_test import day_in_manila
from server_test import EXECUTABLE, request, server


PORT = 8081
SIGNATURE = b"\x89PNG\r\n\x1a\n"


def chunk(kind, data):
    return pack(">I", len(data)) + kind + data + pack(">I", crc32(kind + data))


def png(color=(147, 78, 85), width=32, height=48, metadata=b""):
    header = chunk(b"IHDR", pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    rows = (b"\0" + bytes(color) * width) * height
    return SIGNATURE + header + (chunk(b"tEXt", metadata) if metadata else b"") + chunk(b"IDAT", compress(rows)) + chunk(b"IEND", b"")


def upload(test, path, source, actor=None, content="image/png", csrf=True, origin=True):
    headers = {"Content-Type": content, "Content-Disposition": 'attachment; filename="ignored.png"'}
    if actor:
        headers["Cookie"] = actor[0]
        if csrf:
            headers["X-CSRF-Token"] = actor[1]
    if origin:
        headers["Origin"] = test.origin
    return request(PORT, path, "PUT", source, headers)[0]


def read(url, actor=None):
    return request(PORT, url, headers={"Cookie": actor[0]} if actor else None)


def check_port():
    with socket.socket() as guard:
        guard.bind(("127.0.0.1", PORT))


def main():
    check_port()
    with TemporaryDirectory(prefix="cover-api-", dir=EXECUTABLE.parent) as temporary:
        directory = Path(temporary)
        database = directory / "cover-review.sqlite3"
        covers = directory / "private-covers"
        test = CatalogTest(PORT, database)
        with server(database, PORT, directory, cover_directory=covers):
            owner, _ = test.account("cover-owner", "owner")
            provider, _ = test.account("cover-provider", "provider")
            student, _ = test.account("cover-student")
            stranger, _ = test.account("cover-stranger")
            book = test.add(provider, {"title": "Isolated cover book", "author": "Fictional Author", "priceCentavos": 2000, "stockOnHand": 3})[0]["data"]["id"]
            path = f"/api/provider/books/{book}/cover"
            assert test.read(book, student)["coverUrl"] is None
            source = png(metadata=b"Comment\0Private draft metadata")
            assert upload(test, path, source) == 401
            assert upload(test, path, source, student) == 403
            assert upload(test, path, source, provider, csrf=False) == 403
            assert upload(test, path, source, provider, origin=False) == 403
            assert upload(test, path, source, provider, content="application/octet-stream") == 415
            for invalid in (b"plain text", source[:-3], source + b"extra data", png(width=2049, height=1),
                            SIGNATURE + chunk(b"IHDR", pack(">IIBBBBB", 10000, 10000, 8, 6, 0, 0, 0)),
                            SIGNATURE + source[8:33] + chunk(b"acTL", b"animation") + source[33:]):
                assert upload(test, path, invalid, provider) == 422
            assert upload(test, path, b"X" * 5_000_001, owner) == 413
            try:
                assert upload(test, path, b"X" * 6_000_001, owner) == 400
            except ConnectionError:
                pass  # The transport may reject the body before the client finishes sending it.
            assert request(PORT, "/api/ready")[0] == 200
            assert not covers.exists()
            assert upload(test, path, source, provider) == 200
            first = test.read(book, student)["coverUrl"]
            status, headers, saved = read(first, student)
            assert status == 200 and headers["Content-Type"] == "image/png" and headers["Cache-Control"] == "no-store"
            assert saved.startswith(SIGNATURE) and b"Private draft metadata" not in saved
            assert read(first)[0] == 401
            assert read(first.rsplit("/", 1)[0] + "/%2e%2e%2fcover.png", student)[0] == 404
            assert read(first.rsplit("/", 1)[0] + "/ignored.png", student)[0] == 404
            assert sorted(p.name for p in covers.iterdir()) == [first.rsplit("/", 1)[1]]
            assert upload(test, path, source[:-3], owner) == 422 and read(first, provider)[2] == saved

            test.sql("CREATE TRIGGER test_cover_failure BEFORE UPDATE OF cover_path ON books BEGIN SELECT RAISE(ABORT,'isolated rollback'); END")
            assert upload(test, path, png((12, 85, 200)), owner) == 500
            assert test.read(book, student)["coverUrl"] == first and read(first, student)[2] == saved
            assert len(list(covers.iterdir())) == 1
            test.sql("DROP TRIGGER test_cover_failure")

            assert upload(test, path, png((12, 85, 200)), owner) == 200
            latest = test.read(book, student)["coverUrl"]
            assert latest != first and read(first, provider)[0] == 404 and read(latest, student)[2] != saved
            assert len(list(covers.iterdir())) == 1
            test.call("/api/study-plans", 201, "POST", {"bookId": book, "deadlineDate": day_in_manila(8).isoformat(), "studyDays": 1}, student)
            test.call(f"/api/provider/books/{book}/archive", 200, "POST", {"reason": "Cover access review"}, owner)
            assert read(latest, stranger)[0] == 404 and read(latest, student)[0] == 200
            assert test.call("/api/study-plans", session=student)[0]["data"][0]["book"]["coverUrl"] == latest
        check_port()
        blocked = directory / "not-a-directory"
        blocked.write_text("isolated storage failure", encoding="utf-8")
        with server(database, PORT, directory, cover_directory=blocked):
            assert upload(test, path, png(), provider) == 500
            assert test.read(book, owner)["coverUrl"] == latest
        check_port()
        with server(database, PORT, directory, cover_directory=covers):
            assert read(latest, owner)[0] == 200
            test.call(path, 403, "DELETE", session=student)
            test.call(path, 200, "DELETE", session=owner)
            assert test.read(book, owner)["coverUrl"] is None and read(latest, owner)[0] == 404
            assert list(covers.iterdir()) == []
            assert test.sql("SELECT count(*) FROM inventory_history WHERE json_extract(details_json,'$.kind') IN ('cover_saved','cover_removed')") == [(3,)]
    check_port()
    print("Cover decoding, normalized storage, rejected inputs, authorization, rollback, archive, and restart passed.")


if __name__ == "__main__":
    main()
