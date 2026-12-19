"""Loopback connection from CarProject to Alibaba Cloud Model Studio."""

import json
import base64
import io
import os
import re
import subprocess
import sys
import threading
import wave
from getpass import getpass
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.request import HTTPRedirectHandler, Request, build_opener


MODEL = 'qwen4-max'
MODE = '/compatible-mode/v1/chat/completions'
LIMIT = 8192
INFERENCE = threading.BoundedSemaphore(1)
VOICE = threading.BoundedSemaphore(1)
PCM_TYPE = 'application/octet-stream'
PROMPT = (
    '你是 CarProject 展厅里的中文奥迪 A5 讲解员。用平实口语，约 50 到 120 个汉字，'
    '优先回答游客针对当前展品的问题。当前展品资料仅描述模拟器效果。可解释通用汽车知识，'
    '车型年款、动力、价格和真实车辆规格在资料不明确时直接说明未确认，不要编造。'
    '区分演示操作与真实车辆。只返回可朗读的纯文本。'
)


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def complete(key, host, body):
    payload = {
        'model': MODEL, 'stream': False, 'enable_thinking': False, 'max_tokens': 320,
        'messages': [{'role': 'system', 'content': PROMPT},
                     {'role': 'user', 'content': json.dumps(body, ensure_ascii=False)}],
    }
    request = Request(f'https://{host}{MODE}', json.dumps(payload).encode(),
                      {'Content-Type': 'application/json', 'Authorization': f'Bearer {key}'})
    with build_opener(NoRedirect).open(request, timeout=18) as response:
        output = json.load(response)
    answer = output['choices'][0]['message']['content']
    if not isinstance(answer, str) or not answer.strip():
        raise ValueError('empty reply')
    return {'source': MODEL, 'answer': answer.strip()[:550]}


def local_speech(operation, data):
    script = Path(__file__).with_name('CarGuideSpeech.ps1')
    powershell = Path(os.environ['SystemRoot']) / 'System32/WindowsPowerShell/v1.0/powershell.exe'
    result = subprocess.run(
        [str(powershell), '-NoLogo', '-NoProfile', '-NonInteractive', '-File', str(script), '-Mode', operation],
        input=data, capture_output=True, check=True, timeout=9, creationflags=subprocess.CREATE_NO_WINDOW,
    )
    return result.stdout.strip()


class GuideHandler(BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def log_message(self, fmt, *args):
        pass

    def send_data(self, code, media, data):
        self.send_response(code)
        self.send_header('Content-Type', media)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def reply(self, code, payload):
        self.send_data(code, 'application/json; charset=utf-8', json.dumps(payload, ensure_ascii=False).encode('utf-8'))

    def read_data(self, limit, media):
        length = int(self.headers.get('Content-Length', '0'))
        if not 0 < length <= limit or self.headers.get_content_type() != media:
            raise ValueError('invalid body')
        return self.rfile.read(length)

    def voice(self):
        if not VOICE.acquire(blocking=False):
            self.reply(429, {'error': 'busy'})
            return
        try:
            if self.path == '/speak':
                text = json.loads(self.read_data(4096, 'application/json')).get('text')
                if not isinstance(text, str) or not 0 < len(text) <= 240:
                    raise ValueError('invalid speech')
                pcm = base64.b64decode(local_speech('speak', text.encode()), validate=True)
                self.send_data(200, PCM_TYPE, pcm)
            else:
                pcm = self.read_data(400000, PCM_TYPE)
                if len(pcm) < 1600 or len(pcm) % 2:
                    raise ValueError('invalid PCM')
                buffer = io.BytesIO()
                with wave.open(buffer, 'wb') as output:
                    output.setparams((1, 2, 16000, 0, 'NONE', 'not compressed'))
                    output.writeframes(pcm)
                text = local_speech('transcribe', base64.b64encode(buffer.getvalue())).decode('utf-8')
                self.reply(200, {'transcript': text[:160]})
        except (ValueError, OSError, AttributeError, KeyError, subprocess.SubprocessError):
            self.reply(503, {'error': 'speech_unavailable'})
        finally:
            VOICE.release()

    def do_POST(self):
        if self.headers.get('Origin') or self.headers.get('Host') != '127.0.0.1:17836':
            self.reply(404, {'error': 'not_found'})
            return
        if self.path in ('/speak', '/transcribe'):
            self.voice()
            return
        if self.path != '/guide':
            self.reply(404, {'error': 'not_found'})
            return
        try:
            raw = json.loads(self.read_data(LIMIT, 'application/json'))
            question, context, previous_question, previous_answer = (
                raw.get(field, '') for field in ('question', 'context', 'previous_question', 'previous_answer')
            )
            if not all(isinstance(val, str) for val in (question, context, previous_question, previous_answer)):
                raise ValueError('invalid field')
            if not question.strip() or len(question) > 160 or len(context) > 850:
                raise ValueError('invalid question')
            body = {'问题': question, '展品资料': context,
                    '上一个问题': previous_question[:160], '上一个回答': previous_answer[:550]}
        except (AttributeError, ValueError, OSError):
            self.reply(400, {'error': 'invalid_question'})
            return
        if not self.server.api_key:
            self.reply(503, {'error': 'missing_key'})
            return
        if not INFERENCE.acquire(blocking=False):
            self.reply(429, {'error': 'busy'})
            return
        try:
            result = complete(self.server.api_key, self.server.api_host, body)
        except HTTPError as exc:
            code = exc.code
            error = 'cloud_auth' if code in (401, 403) else 'cloud_busy' if code == 429 else 'cloud_error'
            self.reply(502, {'error': error})
        except (URLError, OSError, ValueError, TypeError, KeyError, IndexError):
            self.reply(502, {'error': 'cloud_error'})
        else:
            self.reply(200, result)
        finally:
            INFERENCE.release()


def main():
    host = os.environ.get('DASHSCOPE_API_HOST', 'dashscope.aliyuncs.com').strip().lower()
    if host != 'dashscope.aliyuncs.com' and not re.fullmatch(r'[a-z0-9-]+\.cn-beijing\.maas\.aliyuncs\.com', host):
        raise SystemExit('DASHSCOPE_API_HOST must be the Beijing API Host, without https:// or a path.')
    with ThreadingHTTPServer(('127.0.0.1', 17836), GuideHandler) as server:
        server.api_host = host
        server.api_key = os.environ.get('DASHSCOPE_API_KEY', '').strip()
        if not server.api_key and '--prompt-key' in sys.argv:
            server.api_key = getpass('Beijing Model Studio API Key: ').strip()
        print(f'CarProject Guide · {MODEL} · loopback 17836 · credential configured={bool(server.api_key)}', flush=True)
        server.serve_forever()


if __name__ == '__main__':
    main()
