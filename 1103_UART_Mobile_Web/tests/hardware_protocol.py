"""Hardware-only serial acceptance. Run only after verified download of this project's firmware."""
import argparse
import json
import time
from datetime import datetime
from pathlib import Path
import serial


def exchange(device,payload,prefix,timeout=3):
    device.write(payload);device.flush();lines=[];end=time.monotonic()+timeout
    while time.monotonic()<end:
        raw=device.readline()
        if not raw:continue
        line=raw.decode('ascii',errors='replace').strip();lines.append(line)
        if line.startswith(prefix):return line,lines
    raise TimeoutError(f'No {prefix}; received {lines!r}')


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--port',default='COM5')
    parser.add_argument('--verified-firmware',action='store_true',required=True,
                        help='Confirm that this exact project was downloaded and verified first.')
    args=parser.parse_args();evidence=Path(__file__).resolve().parents[1]/'evidence'
    records=[]
    with serial.Serial(args.port,115200,timeout=.2,write_timeout=1) as device:
        # Reproducible offsets of exactly 1..6 bytes, no arbitrary/random date bytes.
        for offset in range(1,7):
            exchange(device,b'\xff','ACK,SYNC')
            device.write(bytes([26,12,1,2,12,0][:offset]));device.flush()
            probe,lines=exchange(device,b'\xff','ACK,SYNC')
            now=datetime.now();payload=bytes([now.year-2000,now.month,now.day,now.isoweekday(),now.hour,now.minute,now.second])
            answer,more=exchange(device,payload,'TIME,')
            expected='TIME,OK,'+now.strftime('%Y-%m-%d %H:%M:%S')
            if answer!=expected:raise AssertionError((answer,expected))
            records.append(dict(test=f'offset_{offset}',probe=probe,result=answer,lines=lines+more,source='real hardware'))
        exchange(device,b'\xff','ACK,SYNC')
        answer,lines=exchange(device,bytes([26,2,30,1,25,0,0]),'TIME,')
        if answer!='TIME,ERR,INVALID':raise AssertionError(answer)
        records.append(dict(test='invalid_complete_calendar',result=answer,lines=lines,source='real hardware'))
    evidence.mkdir(exist_ok=True)
    (evidence/'hardware_protocol.json').write_text(json.dumps(records,ensure_ascii=False,indent=2),encoding='utf-8')
    print('Hardware protocol results saved. LCD/keys/sensor/phone still require observed evidence.')
if __name__=='__main__':main()
