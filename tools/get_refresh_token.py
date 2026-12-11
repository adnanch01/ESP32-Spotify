#!/usr/bin/env python3
"""One-time helper: get a Spotify refresh token (PKCE, no client secret needed).

Usage:  python tools/get_refresh_token.py <CLIENT_ID>

Prerequisite: in the Spotify developer dashboard, add this Redirect URI to your app:
    http://127.0.0.1:8888/callback
"""
import base64
import hashlib
import json
import secrets
import sys
import threading
import urllib.parse
import urllib.request
import webbrowser
from http.server import BaseHTTPRequestHandler, HTTPServer

REDIRECT = "http://127.0.0.1:8888/callback"
SCOPES = "user-read-playback-state user-modify-playback-state user-read-currently-playing"


def main():
    client_id = sys.argv[1] if len(sys.argv) > 1 else input("Spotify Client ID: ").strip()
    verifier = secrets.token_urlsafe(64)[:100]
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    state = secrets.token_urlsafe(16)
    result = {}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
            if self.path.startswith("/callback"):
                result["code"] = q.get("code", [None])[0]
                result["state"] = q.get("state", [None])[0]
                result["error"] = q.get("error", [None])[0]
                self.send_response(200)
                self.send_header("Content-Type", "text/html")
                self.end_headers()
                self.wfile.write(b"<h2>Done - you can close this tab.</h2>")
                threading.Thread(target=self.server.shutdown, daemon=True).start()
            else:
                self.send_response(404)
                self.end_headers()

        def log_message(self, *a):
            pass

    url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
        "client_id": client_id, "response_type": "code", "redirect_uri": REDIRECT,
        "scope": SCOPES, "code_challenge_method": "S256", "code_challenge": challenge, "state": state,
    })
    server = HTTPServer(("127.0.0.1", 8888), Handler)
    print("Opening browser to authorize...\nIf it doesn't open, visit:\n" + url)
    webbrowser.open(url)
    server.serve_forever()

    if result.get("error") or not result.get("code") or result.get("state") != state:
        sys.exit(f"Authorization failed: {result}")

    data = urllib.parse.urlencode({
        "grant_type": "authorization_code", "code": result["code"], "redirect_uri": REDIRECT,
        "client_id": client_id, "code_verifier": verifier,
    }).encode()
    req = urllib.request.Request("https://accounts.spotify.com/api/token", data=data)
    with urllib.request.urlopen(req) as r:
        tok = json.load(r)
    print("\nAdd this to src/secrets.h:\n")
    print(f'#define SPOTIFY_CLIENT_ID "{client_id}"')
    print(f'#define SPOTIFY_REFRESH_TOKEN "{tok["refresh_token"]}"')


if __name__ == "__main__":
    main()
