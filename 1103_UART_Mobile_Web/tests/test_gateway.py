"""Fixed software fixtures. These tests are not real hardware measurements."""
import importlib.util
import json
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen
from http.server import ThreadingHTTPServer
ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('gateway',ROOT/'gateway.py')
mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)

class GatewayTests(unittest.TestCase):
    def setUp(self):
        self.g=mod.Gateway('SOFTWARE-TEST')
        self.g.state['connected']=True
    def test_cache_error_and_expiry(self):
        with patch.object(mod.time,'monotonic',return_value=100): self.g._parse_line('ENV,23.5,47.0')
        previous=self.g.snapshot()['received_at']
        self.g._parse_line('ERR,DHT11')
        with patch.object(mod.time,'monotonic',return_value=108):
            s=self.g.snapshot();self.assertEqual(s['freshness'],'expired')
            self.assertEqual(s['sensor'],'error');self.assertEqual(s['temperature'],23.5)
            self.assertEqual(s['received_at'],previous)
        self.g._parse_line('ENV,nan,20');self.assertEqual(len(self.g.history),1)
        self.g._parse_line('ENV,25,101');self.assertEqual(len(self.g.history),1)
        self.g.state['connected']=False
        self.assertEqual(self.g.snapshot()['sensor'],'disconnected')
    def test_bounded_history(self):
        for _ in range(181):self.g._parse_line('ENV,24.0,50.0')
        self.assertEqual(len(self.g.history),180)
        self.assertEqual(len(mod.Gateway('SOFTWARE-TEST').history),0)
    def test_confirmation_required(self):
        self.assertEqual(self.g.queue_time_sync()[0],202)
        self.assertEqual(self.g.state['time_sync'],'pending')
        self.assertEqual(self.g.queue_time_sync()[0],409)
        self.g._parse_line('TIME,OK,2026-12-01 12:00:00')
        self.assertEqual(self.g.state['time_sync'],'pending')
        self.g.sync_phase='result';self.g.expected_time='2026-12-01 12:00:00'
        self.g._parse_line('ACK,7');self.assertEqual(self.g.state['time_sync'],'pending')
        self.g._parse_line('TIME,OK,2026-12-01 12:00:01')
        self.assertEqual(self.g.state['time_sync'],'pending')
        self.g._parse_line('TIME,OK,2026-12-01 12:00:00')
        self.assertEqual(self.g.state['time_sync'],'confirmed')
    def test_http_cache_and_unavailable_serial(self):
        self.g.state['connected']=False
        server=ThreadingHTTPServer(('127.0.0.1',0),mod.Handler);server.gateway=self.g
        thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
        base='http://127.0.0.1:'+str(server.server_port)
        try:
            for _ in range(2):
                with urlopen(base+'/api/state') as r:self.assertFalse(json.load(r)['connected'])
            with urlopen(base+'/') as r:self.assertIn(b'<canvas',r.read())
            with self.assertRaises(HTTPError) as context:urlopen(Request(base+'/api/time',method='POST'))
            self.assertEqual(context.exception.code,503)
        finally:server.shutdown();server.server_close();thread.join()
if __name__=='__main__':unittest.main(verbosity=2)
