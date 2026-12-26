#!/usr/bin/env python3
"""Offline stdio fixture for the four supported multi-turn protocols."""
import json
import os
from pathlib import Path
import sys
import time

binary = Path(sys.argv[0])
provider = binary.name
args = sys.argv[1:]
assert 'OPENAI_API_KEY' not in os.environ
assert 'ANTHROPIC_API_KEY' not in os.environ
assert 'GEMINI_API_KEY' not in os.environ


def log(kind):
    with (binary.parent / 'events').open('a') as output:
        print(json.dumps(dict(pid=os.getpid(), kind=kind, provider=provider)), file=output)


def send(obj):
    event = json.dumps(obj)
    sys.stdout.write(event[:8])
    sys.stdout.flush()
    time.sleep(0.002)
    print(event[8:], flush=True)


log('start')
if provider == 'codex':
    assert args[:3] == ['app-server', '--listen', 'stdio://']
    assert '--ignore-user-config' not in args
    assert 'shell_tool' in args and 'plugins' in args and 'mcp_servers={}' in args
elif provider == 'gemini':
    assert '--acp' in args
elif provider == 'claude':
    assert '--no-session-persistence' in args and '--verbose' in args
    assert args[args.index('--tools') + 1] == ''
    assert args.count('stream-json') == 2
elif provider == 'agy':
    assert '--sandbox' in args and args.count('stream-json') == 2
    send(dict(event='init'))
else:
    raise AssertionError(provider)

turn = 0
for raw in sys.stdin:
    obj = json.loads(raw)
    method = obj.get('method')
    params = obj.get('params', {})
    rid = obj.get('id')
    if method == 'initialize':
        send(dict(id=rid, result=dict(protocolVersion=1)))
        continue
    if method == 'initialized':
        continue
    if method == 'thread/start':
        assert params['ephemeral'] and params['sandbox'] == 'read-only'
        assert params['approvalPolicy'] == 'never'
        assert params['model'].startswith('fixture')
        send(dict(id=rid, result=dict(thread=dict(id='thread'))))
        continue
    if method == 'session/new':
        assert params['mcpServers'] == [] and os.path.isabs(params['cwd'])
        send(dict(id=rid, result=dict(sessionId='s')))
        continue
    if provider == 'codex':
        assert method == 'turn/start' and params['threadId'] == 'thread'
        assert 'action' in params['outputSchema']['properties']
        assert params['effort'] == 'high'
        text = params['input'][0]['text']
    elif provider == 'gemini':
        assert method == 'session/prompt' and params['sessionId'] == 's'
        text = params['prompt'][0]['text']
    else:
        assert obj.get('type', obj.get('event')) == 'user'
        text = obj['message']['content']
    state = json.loads(text.splitlines()[1])['browser_state']
    turn += 1
    log('turn')
    if state.get('crash'):
        sys.exit(7)
    if state.get('wait'):
        time.sleep(15)
    if state.get('oversize'):
        print('x' * 530000, flush=True)
        continue
    answer = dict(answer=f"turn {turn} on {state['page']}", open_url='', find_text='',
                  action=dict(kind=state.get('action', 'click'), target=turn, value=''))
    usage = dict(inputTokens=turn * 10, outputTokens=turn, cachedInputTokens=2)
    if provider == 'codex':
        tid = str(turn)
        send(dict(id=rid, result=dict(turn=dict(id=tid))))
        event = dict(threadId='thread', turnId=tid)
        send(dict(method='thread/tokenUsage/updated', params=dict(**event, tokenUsage=dict(last=usage))))
        send(dict(method='item/completed', params=dict(**event, item=dict(type='agentMessage', text=json.dumps(answer)))))
        send(dict(method='turn/completed', params=dict(threadId='thread', turn=dict(id='stale', status='failed'))))
        send(dict(method='turn/completed', params=dict(threadId='thread', turn=dict(id=tid, status='completed'))))
    elif provider == 'gemini':
        for session, piece in [('wrong', 'discard'), ('s', json.dumps(answer)[:12]), ('s', json.dumps(answer)[12:])]:
            update = dict(sessionUpdate='agent_message_chunk', content=dict(type='text', text=piece))
            send(dict(method='session/update', params=dict(sessionId=session, update=update)))
        result = dict(stopReason='end_turn', usage=usage)
        if turn == 2:
            result = dict(stopReason='end_turn', _meta=dict(quota=dict(token_count=dict(input_tokens=20, output_tokens=2))))
        send(dict(id=rid, result=result))
    elif provider == 'claude':
        send(dict(type='assistant', message=dict(content='intermediate')))
        send(dict(type='result', structured_output=answer, usage=dict(input_tokens=turn * 10, output_tokens=turn)))
    else:
        send(dict(event='step_update', step_update=dict(step_type='thinking')))
        send(dict(event='result', result=dict(status='SUCCESS', structured_output=answer,
                                             usage=dict(input_tokens=turn * 10, output_tokens=turn))))
