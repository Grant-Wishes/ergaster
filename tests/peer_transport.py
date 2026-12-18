"""Optional transport for sandboxed runners that allow socketpair but deny bind.
No named listener or pathname recovery is tested by this fixture.
"""
import socket
import subprocess
from pathlib import Path


def peers(exe, project=""):
    clients, servers = zip(*(socket.socketpair() for _ in range(3)))
    fds = tuple(s.fileno() for s in servers)
    host = subprocess.Popen([str(Path(exe).with_name("agent_peers")), str(project), *map(str, fds)], pass_fds=fds)
    for s in servers:
        s.close()
    print("Transport: three anonymous AF_UNIX socket pairs (no bind)")
    return host, clients
