"""Local WaterBench status for Chrome. No serial access, commands or HTTP listeners."""
from pathlib import Path
import datetime as dt
import json
import os
import subprocess
import time
import urllib.request
import webbrowser

ROOT = Path(__file__).resolve().parents[1]
PROFILE = ROOT.parent / 'CrabSenseKiosk' / 'waterbench-start.local.json'
URL = 'http://127.0.0.1:8090/api/water-bench/status'


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def load(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def status(profile, key):
    client = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())
    request = urllib.request.Request(URL, headers={'X-Water-Bench-Key':key})
    with client.open(request, timeout=2) as response:
        raw = json.load(response)
    if not raw.get('identified'):
        return {'error':'boards'}
    for role, revision in [('master',3), ('slave',2)]:
        board = raw[role]
        if (board['hardwareId'].lower() != profile[role+'HardwareId'].lower()
                or board['role'] != role or board['revision'] != revision
                or not board['outputsEnabled'] or not board['espNowFlowEnabled']):
            return {'error':'identity'}
    t = raw.get('telemetry') or {}
    masks = ('relay_mask','cal_mask','dirty_mask')
    if any(k not in t for k in masks):
        return {'error':'waiting'}
    measured = dt.datetime.fromisoformat(raw['telemetryReceivedAt'])
    take = lambda obj, keys: {k:obj.get(k) for k in keys.split()}
    ports = {r:[p['portId'] for p in sorted((p for p in raw[r]['ports']
             if p['direction']=='output'),key=lambda v:v['channel'])] for r in ['master','slave']}
    if ports['master'] != ['unused-y1','sample-pump','no2-drain','no3-drain',
                          'nh3-drain','distilled-water-pump','total-drain','light']:
        return {'error':'identity'}
    if ports['slave'] != ['no2-reagent-1','no2-reagent-2','no3-reagent-1','no3-reagent-2',
                         'no3-reagent-3','nh3-reagent-1','nh3-reagent-2','reserve-dosing']:
        return {'error':'identity'}
    return dict(at=round(measured.timestamp()*1000), ip=profile['kioskAddress'],
                t=take(t,'link armed local relay_mask slave_ch slave_state cal_mask dirty_mask storage_ok clean_step temp_c ph tds'),
                **take(raw,'controlEnabled remoteControlEnabled recoveryRequired gatewayReady scheduleReadiness startPending spoolCapacity'),
                active=bool(raw.get('activeBatch')), pending=bool(raw.get('pendingCommandId')),
                prompt=take(raw.get('operatorPrompt') or {},'analyte step message'),
                profiles={k:len(v) for k,v in (raw.get('pumpProfiles') or {}).items() if k in ('assay','clean')})


def publish(folder, data):
    # Only whitelisted values go to the browser. An expired reading clears the display.
    tmp = folder / ('frame-%d.tmp' % os.getpid())
    tmp.write_text('window.showBench('+json.dumps(data,ensure_ascii=True)+');', encoding='ascii')
    tmp.replace(folder / 'waterbench-frame.js')


def main():
    profile = load(PROFILE)
    local = load(Path(profile['settingsPath']))
    assert profile['kioskAddress']==local['address']
    folder = ROOT / '.pio' / 'waterbench-view'
    folder.mkdir(parents=True, exist_ok=True)
    page = folder / 'waterbench.html'
    page.write_bytes(Path(__file__).with_suffix('.html').read_bytes())
    chrome = Path(os.environ.get('PROGRAMFILES','C:/Program Files'))/'Google/Chrome/Application/chrome.exe'
    opened = False
    # Leave no permanent service. Restart this script to renew the local viewer.
    until = time.monotonic()+7200
    while time.monotonic()<until:
        try:
            data = status(profile,local['operator'])
        except Exception:
            data = {'error':'kiosk'}
        try:
            publish(folder, data)
        except PermissionError:
            time.sleep(.4)
            continue
        if not opened:
            if chrome.exists():
                subprocess.Popen([str(chrome),page.as_uri()])
            else:
                webbrowser.open(page.as_uri())
            opened = True
        time.sleep(1.5)


if __name__=='__main__':
    main()
