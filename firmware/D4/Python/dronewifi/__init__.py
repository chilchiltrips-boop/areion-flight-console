"""F450 DroneWiFiTelemetry v4. Sync, standard library only, direct AP UDP."""
from importlib.resources import files
import json
import math
import secrets
import socket
import threading
import time

SCHEMA = json.loads(files(__package__).joinpath("schema.json").read_text(encoding="utf8"))
GROUPS = SCHEMA["groups"]


class FCError(RuntimeError):
    """Controller returned an error or the response could not be verified."""


def _field(field, raw):
    if field["integer"]:
        return int(raw)
    value = float(raw)
    # Decimal limits sometimes fall between two float32 values.
    for limit in (field["min"],field["max"]):
        if math.isclose(value, limit, rel_tol=1e-7):
            return float(limit)
    return value


def _now():
    return int(time.monotonic() * 1000)


class FC:
    def __init__(self, host="192.168.4.1", port=8080, timeout=0.35):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.connect((host, port))
        self.timeout = timeout
        self.boot = self.owner = None
        self._id = self._seq = self._rc = 0
        self._nonce = secrets.randbelow(2**32 - 1) + 1
        self._lock = threading.RLock()
        self._delta = 0

    def __enter__(self):
        try:
            self.hello()
            return self
        except BaseException:
            self.sock.close()
            raise

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.owner:
            try:
                self.release()
            except (OSError, FCError):
                pass
        self.sock.close()

    def _call(self, *args, tries=2):
        with self._lock:
            self._id = self._id % 4294967295 + 1
            request = ("D4,"+str(self._id)+","+",".join(map(str, args))).encode("ascii")
            if len(request)>511:
                raise ValueError("Frame too large")
            for attempt in range(tries):
                before = _now()
                self.sock.send(request)
                end = before + (65 if args[0]=="RC" else self.timeout*1000)
                while _now() < end:
                    self.sock.settimeout(max(.001, (end-_now())/1000))
                    try:
                        parts = self.sock.recv(2048).decode("ascii").split(",")
                    except socket.timeout:
                        break
                    if len(parts)<6 or parts[:2]!=["D4",str(self._id)]:
                        continue
                    boot, clock = map(int,parts[2:4])
                    if self.boot and boot!=self.boot:
                        self.owner = None
                        self.boot = None
                        raise FCError("FC_REBOOTED")
                    if not self.boot and args[0]!="HELLO":
                        raise FCError("HELLO_REQUIRED")
                    self.boot = boot
                    if _now()-before < 100 and attempt==0:
                        self._delta = clock - before - (_now()-before)//2
                    if parts[4]!="OK":
                        if parts[5]=="SESSION":
                            self.owner=None
                        raise FCError(parts[5])
                    return parts[5:]
            raise TimeoutError("FC timeout. Read state before retrying a change.")

    def hello(self):
        a = self._call("HELLO")
        if a[:2]!=["HELLO","4"]:
            raise FCError("PROTOCOL")
        return {"boot":self.boot,"generation":int(a[2]),"escPin":bool(int(a[3]))}

    def claim(self, key):
        if not self.boot:
            self.hello()
        if not key or "," in key:
            raise ValueError("An edit key is required")
        r = self._call("CLAIM", self.boot, self._nonce, key)
        if r[0]!="OWNER":
            raise FCError("OWNER")
        new_owner=int(r[1])
        if new_owner!=self.owner:
            self._seq=self._rc=0
        self.owner=new_owner
        return self

    def _write(self, op, *args):
        with self._lock:
            if not self.owner:
                raise FCError("CLAIM_REQUIRED")
            if op=="RC":
                self._rc+=1
                seq=self._rc
            else:
                self._seq+=1
                seq=self._seq
            return self._call(op,self.owner,seq,(_now()+self._delta)&0xffffffff,*args,
                              tries=1 if op in ("RC","ACT","RELEASE") else 2)

    def keep(self):
        """Only needed for an idle writer. Never extends RC freshness."""
        return self._write("KEEP")[0]

    def release(self):
        self._write("RELEASE")
        self.owner=None

    def get(self, name):
        fields=GROUPS[name]
        a=self._call("GET",name)
        if a[:2]!=["GROUP",name] or len(a)!=3+len(fields):
            raise FCError("BAD_GROUP")
        return {"group":name, "revision":int(a[2]),"values":{
            f["name"]: _field(f,x)
            for f,x in zip(fields,a[3:])}}

    def save(self, group):
        """One complete group per transaction. Always read back and verify."""
        name, values = group["group"], group["values"]
        fields=GROUPS[name]
        if set(values)!={f["name"] for f in fields}:
            raise ValueError("Incomplete or unknown fields")
        nums=[]
        for f in fields:
            v=values[f["name"]]
            if type(v) not in (int,float) or not math.isfinite(v) or not f["min"]<=v<=f["max"] or (f["integer"] and type(v)!=int):
                raise ValueError(f["name"])
            nums.append(v)
        r=self._write("SAVE",name,group["revision"],*nums)
        if r[:2]!=["SAVED",name]:
            raise FCError("SAVE_ACK")
        result=self.get(name)
        if int(r[2])!=result["revision"] or not all(
            math.isclose(v, result["values"][f["name"]], rel_tol=1e-6,abs_tol=1e-9)
            for f,v in zip(fields,nums)):
            raise FCError("VERIFY_FAILED")
        return result

    def live(self):
        r=self._call("LIVE")
        if r[0]!="LIVE" or len(r)!=len(SCHEMA["live"])+1:
            raise FCError("LIVE_LENGTH")
        return dict(zip(SCHEMA["live"],map(float,r[1:])))

    def send_control(self, channels):
        if len(channels)!=8 or any(type(c)!=int or not 1000<=c<=2000 for c in channels):
            raise ValueError("CH1..CH8 require integers 1000..2000")
        return self._write("RC",*channels)[0]

    def action(self, name, *args):
        if name not in ("GYRO","MODE","ARM","DISARM","ESC_SCHEDULE","ESC_CANCEL"):
            raise ValueError(name)
        return self._write("ACT",name,*args)[0]
