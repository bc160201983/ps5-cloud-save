import http.server
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
import unittest
import hashlib

ROOT = Path(__file__).resolve().parents[1]

class WorkerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.spool = self.root / 'spool'
        self.spool.mkdir()
        self.cert = self.root / 'cert.pem'
        key = self.root / 'key.pem'
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                        '-keyout', str(key), '-out', str(self.cert), '-days', '1',
                        '-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost'],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.objects = {}
        self.status = 201
        self.manifest_status = 201
        self.collections=set()
        self.puts=[]
        self.gets=[]
        self.truncate_upload=False
        self.corrupt_upload=False
        parent = self
        class Handler(http.server.BaseHTTPRequestHandler):
            def empty(self, status):
                # Delimit empty responses explicitly. Waiting for a TLS close
                # makes libcurl report a receive error on some test hosts.
                self.send_response(status)
                if status not in (204, 304):
                    self.send_header('Content-Length', '0')
                self.end_headers()

            def do_MKCOL(self):
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':
                    self.empty(401)
                elif self.path in parent.collections:
                    self.empty(405)
                else:
                    parent.collections.add(self.path)
                    self.empty(201)
            def do_PROPFIND(self):
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':
                    self.empty(401);return
                prefix=self.path.rstrip('/')+'/'
                matches=[p for p in parent.objects if p.startswith(prefix)]
                if not matches and self.path.rstrip('/')!='/backups' and self.path.rstrip('/') not in parent.collections:
                    self.empty(404);return
                xml='<d:multistatus xmlns:d="DAV:">'+''.join('<d:response><d:href>'+p+'</d:href></d:response>' for p in matches)+'</d:multistatus>'
                data=xml.encode();self.send_response(207);self.send_header('Content-Length',str(len(data)));self.end_headers();self.wfile.write(data)
            def do_GET(self):
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':
                    self.empty(401); return
                if parent.status != 201:
                    self.empty(parent.status); return
                body=parent.objects.get(self.path)
                if body is None:
                    self.empty(404); return
                parent.gets.append(self.path)
                self.send_response(200)
                self.send_header('Content-Length',str(len(body)))
                self.end_headers(); self.wfile.write(body)
            def do_HEAD(self):
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':
                    self.empty(401);return
                if parent.status != 201:
                    self.empty(parent.status);return
                body=parent.objects.get(self.path)
                self.send_response(200 if body is not None else 404)
                if body is not None:self.send_header('Content-Length',str(len(body)))
                self.end_headers()
            def do_DELETE(self):
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':status=401
                elif parent.status!=201:status=parent.status
                else:status=204 if parent.objects.pop(self.path,None) is not None else 404
                self.empty(status)
            def do_PUT(self):
                body = self.rfile.read(int(self.headers['Content-Length']))
                if self.headers.get('Authorization') != 'Basic dXNlcjpwYXNz':
                    self.empty(401)
                else:
                    status=parent.manifest_status if self.path.endswith('.identity') else parent.status
                    if status == 201:
                        parent.puts.append(self.path)
                        parent.objects[self.path] = (bytes([body[0]^1])+body[1:]) if parent.corrupt_upload and body and not self.path.endswith('.identity') else body
                        if parent.truncate_upload and not self.path.endswith('.identity'):parent.objects[self.path]=body[:-1]
                    self.empty(status)
            def log_message(self, *args): pass
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(self.cert, key)
        # Wrap accepted sockets, rather than a listening socket. MSYS2's socket
        # layer reports EAGAIN when Python probes an unconnected TLS listener.
        class TLSServer(http.server.ThreadingHTTPServer):
            def get_request(self):
                connection,address=super().get_request()
                connection.settimeout(10)
                try:return ctx.wrap_socket(connection,server_side=True),address
                except Exception:
                    connection.close()
                    raise
        self.server = TLSServer(('127.0.0.1', 0), Handler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.env = dict(os.environ, PSCLOUD_URL=f'https://localhost:{self.server.server_port}/backups',
                        PSCLOUD_USER='user', PSCLOUD_PASSWORD='pass', PSCLOUD_CA_BUNDLE=str(self.cert), PSCLOUD_FULL_CHECK='1')
    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.tmp.cleanup()
    def run_worker(self, **overrides):
        return subprocess.run([str(ROOT/'cloud-worker'), str(self.spool), '--once'],
                              env=dict(self.env, **overrides), capture_output=True, timeout=15)
    def job(self):
        p = self.spool/'console-user-game-unique.zip.ready'
        p.write_bytes(b'opaque archive payload\x00\xff')
        return p
    def test_upload_and_no_repeat(self):
        p = self.job()
        body = p.read_bytes()
        self.assertEqual(self.run_worker().returncode, 0)
        self.assertFalse(p.exists())
        self.assertTrue(p.with_name(p.name[:-6]+'.sent').exists())
        self.assertEqual(next(iter(self.objects.values())), body)
        self.objects.clear()
        self.assertEqual(self.run_worker().returncode, 0)
        self.assertFalse(self.objects)
    def test_failure_survives_restart(self):
        p = self.job()
        self.status = 503
        self.assertEqual(self.run_worker().returncode, 1)
        self.assertTrue(p.exists())
        self.status = 201
        self.assertEqual(self.run_worker().returncode, 0)
        self.assertFalse(p.exists())
    def test_auth_failure_preserves_job(self):
        p = self.job()
        self.assertEqual(self.run_worker(PSCLOUD_PASSWORD='wrong').returncode, 1)
        self.assertTrue(p.exists())
    def test_successful_http_upload_with_corrupt_content_keeps_local_backup(self):
        p=self.job();original=p.read_bytes();self.corrupt_upload=True
        self.assertEqual(self.run_worker().returncode,1)
        self.assertEqual(p.read_bytes(),original)
        self.assertFalse(p.with_name(p.name[:-6]+'.sent').exists())
        self.corrupt_upload=False
        self.assertEqual(self.run_worker().returncode,0)
        self.assertEqual(next(iter(self.objects.values())),original)
    def test_untrusted_tls_rejected(self):
        p = self.job()
        self.assertEqual(self.run_worker(PSCLOUD_CA_BUNDLE='').returncode, 1)
        self.assertTrue(p.exists())
    def test_incomplete_and_symlink_not_uploaded(self):
        (self.spool/'unfinished.part').write_bytes(b'partial')
        target = self.root/'private'
        target.write_bytes(b'secret')
        (self.spool/'link.zip.ready').symlink_to(target)
        self.assertEqual(self.run_worker().returncode, 1)
        self.assertFalse(self.objects)
    def test_plain_http_refused(self):
        self.assertEqual(self.run_worker(PSCLOUD_URL='http://localhost/backups').returncode, 2)

    def structured_job(self):
        p=self.job();body=p.read_bytes()
        (self.spool/(p.name[:-6]+'.identity')).write_text('USER_ID=1eb70483\nTITLE=PPSA02433\nSAVE_NAME=PlayerSaveSlot0Save\nSHA256='+hashlib.sha256(body).hexdigest()+'\n')
        return p

    def test_game_user_slot_folders_and_commit(self):
        p=self.structured_job();self.assertEqual(self.run_worker().returncode,0)
        prefix='/backups/Crash%20Bandicoot%204%20-%20PPSA02433/User-1eb70483/PlayerSaveSlot0Save/'
        self.assertIn(prefix+p.name[:-6],self.objects)
        self.assertIn(prefix+'.pscloud/'+p.name[:-6]+'.identity',self.objects)

    def test_failed_manifest_commit_retains_ready_job(self):
        p=self.structured_job();self.manifest_status=503
        self.assertEqual(self.run_worker().returncode,1);self.assertTrue(p.exists())
        self.manifest_status=201;self.assertEqual(self.run_worker().returncode,0)

    def test_corrupt_remote_copy_is_reuploaded_instead_of_skipped(self):
        p=self.structured_job();original=p.read_bytes()
        self.assertEqual(self.run_worker().returncode,0)
        sent=p.with_name(p.name[:-6]+'.sent');sent.rename(p)
        remote=next(k for k in self.objects if not k.endswith('.identity'))
        self.objects[remote]=bytes([original[0]^1])+original[1:]
        self.puts.clear()
        self.assertEqual(self.run_worker().returncode,0)
        self.assertIn(remote,self.puts);self.assertEqual(self.objects[remote],original)

    def test_default_check_does_not_download_the_upload_again(self):
        p=self.structured_job();self.assertEqual(self.run_worker(PSCLOUD_FULL_CHECK='0').returncode,0)
        archive=next(k for k in self.objects if not k.endswith('.identity'))
        self.assertNotIn(archive,self.gets)  # a HEAD with the size, not a second transfer
        self.assertTrue(any(k.endswith('.identity') for k in self.objects))
        # Already in the cloud: skipped without downloading it either.
        sent=p.with_name(p.name[:-6]+'.sent');sent.rename(p);self.puts.clear()
        self.assertEqual(self.run_worker(PSCLOUD_FULL_CHECK='0').returncode,0)
        self.assertNotIn(archive,self.puts);self.assertNotIn(archive,self.gets)

    def test_default_check_catches_a_stored_copy_of_the_wrong_size(self):
        p=self.structured_job();self.truncate_upload=True
        self.assertEqual(self.run_worker(PSCLOUD_FULL_CHECK='0').returncode,1);self.assertTrue(p.exists())
        self.assertFalse(any(k.endswith('.identity') for k in self.objects))

    def test_corrupt_upload_does_not_publish_identity_commit(self):
        p=self.structured_job();self.corrupt_upload=True
        self.assertEqual(self.run_worker().returncode,1);self.assertTrue(p.exists())
        self.assertFalse(any(k.endswith('.identity') for k in self.objects))

    def test_identity_traversal_rejected(self):
        p=self.structured_job();meta=self.spool/(p.name[:-6]+'.identity')
        meta.write_text(meta.read_text().replace('PlayerSaveSlot0Save','../private'))
        self.assertEqual(self.run_worker().returncode,1);self.assertFalse(self.objects)

if __name__ == '__main__': unittest.main()
