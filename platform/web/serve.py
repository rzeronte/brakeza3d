"""Servidor local para probar la build web: python platform/web/serve.py [carpeta] [puerto]

Manda las cabeceras COOP/COEP, sin las que el navegador no da SharedArrayBuffer y los hilos de wasm no arrancan.
"""
import http.server
import socketserver
import sys
import os


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm"}

    def do_POST(self):
        # Líneas de log que manda remote_log.js (build con -DBRAKEZA_WEB_REMOTE_LOG=ON): van a web_log.txt
        if self.path == "/__log":
            n = int(self.headers.get("Content-Length", 0))
            line = self.rfile.read(n).decode("utf-8", "replace")
            with open("web_log.txt", "a", encoding="utf-8") as f:
                f.write(line + "\n")
            self.send_response(204)
            self.end_headers()
        else:
            self.send_error(404)

    def log_message(self, fmt, *args):
        if "/__log" not in str(args[0] if args else ""):
            super().log_message(fmt, *args)

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


if __name__ == "__main__":
    folder = sys.argv[1] if len(sys.argv) > 1 else "build-web"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8099
    os.chdir(folder)
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("127.0.0.1", port), Handler) as httpd:
        print(f"http://127.0.0.1:{port}/Brakeza3D.html")
        httpd.serve_forever()
