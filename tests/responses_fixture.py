"""Emit a terminal Responses event for the loopback Studio peers."""

import json


def send_response_event(peer, response):
    assert peer.headers["Accept"] == "text/event-stream"
    event = dict(type="response." + response["status"], response=response)
    data = f"data: {json.dumps(event)}\n\n".encode()
    peer.send_response(200)
    peer.send_header("Content-Type", "text/event-stream")
    peer.send_header("Content-Length", str(len(data)))
    peer.end_headers()
    peer.wfile.write(data)
