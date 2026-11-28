"""Loopback-only UDP impairment for the SDK Sandbox smoke test."""

import heapq
import random
import select
import socket
import threading
import time


class UdpProfile:
    def __init__(self, server_port):
        self.server = ("127.0.0.1", int(server_port))
        self.sockets = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(2)]
        for endpoint in self.sockets:
            endpoint.bind(("127.0.0.1", 0))
        self.port = str(self.sockets[0].getsockname()[1])
        self.random = random.Random(303)
        self.stop = threading.Event()
        self.clean = threading.Event()
        self.worker = threading.Thread(target=self.forward)
        self.seen = self.lost = self.reordered = 0

    def __enter__(self):
        self.worker.start()
        return self

    def __exit__(self, *_):
        self.stop.set()
        self.worker.join()
        for endpoint in self.sockets:
            endpoint.close()

    def forward(self):
        queue = []
        client = None
        downstream, upstream = self.sockets
        sequence = 0
        latest = {upstream: 0, downstream: 0}
        while not self.stop.is_set():
            now = time.monotonic()
            while queue and (queue[0][0] <= now or self.clean.is_set()):
                _, sent, endpoint, address, payload = heapq.heappop(queue)
                if sent < latest[endpoint]:
                    self.reordered += 1
                latest[endpoint] = max(latest[endpoint], sent)
                endpoint.sendto(payload, address)
            timeout = min(0.01, max(0, queue[0][0] - now)) if queue else 0.01
            for source in select.select(self.sockets, [], [], timeout)[0]:
                payload, address = source.recvfrom(65535)
                if source is downstream:
                    client = address
                    target, destination = upstream, self.server
                elif client and address == self.server:
                    target, destination = downstream, client
                else:
                    continue
                if self.clean.is_set():
                    target.sendto(payload, destination)
                    continue
                self.seen += 1
                if self.random.random() < 0.02:
                    self.lost += 1
                    continue
                delay = self.random.uniform(0.04, 0.06)
                if self.seen % 37 == 0:
                    delay += 0.09
                sequence += 1
                heapq.heappush(queue, (time.monotonic() + delay, sequence, target, destination, payload))
