"""Run from PyCharm or a terminal. The default action only reads live state."""
import argparse
import getpass
import json
import time
from dronewifi import FC, GROUPS

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--host",default="192.168.4.1")
    p.add_argument("--port",type=int,default=8080)
    sub=p.add_subparsers(dest="cmd")
    sub.add_parser("live")
    read=sub.add_parser("get")
    read.add_argument("group",choices=list(GROUPS))
    edit=sub.add_parser("save")
    edit.add_argument("group",choices=list(GROUPS))
    edit.add_argument("fields",nargs="+",help="field=value, e.g. PRateRoll=1")
    sub.add_parser("neutral-test",help="Props off. Sends neutral controls for 3 s, then stops.")
    sub.add_parser("gyro")
    args=p.parse_args()
    with FC(args.host,args.port) as fc:
        if args.cmd in (None,"live"):
            print(json.dumps(fc.live(),indent=2))
        elif args.cmd=="get":
            print(json.dumps(fc.get(args.group),indent=2))
        else:
            key=getpass.getpass("FC edit key: ")
            fc.hello()
            fc.claim(key)
            if args.cmd=="save":
                data=fc.get(args.group)
                for pair in args.fields:
                    field,val=pair.split("=",1)
                    if field not in data["values"]:
                        raise ValueError(f"Unknown field {field}")
                    data["values"][field]=json.loads(val)
                print(json.dumps(fc.save(data),indent=2))
            elif args.cmd=="gyro":
                print(fc.action("GYRO"))
            else:
                until=time.monotonic()+3
                while time.monotonic()<until:
                    t=time.monotonic()
                    fc.send_control([1500,1500,1000,1500,1000,1500,1500,1500])
                    time.sleep(max(0,0.02-(time.monotonic()-t)))
                time.sleep(.35)
                print(fc.live())

if __name__=="__main__":
    main()
