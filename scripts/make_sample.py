#!/usr/bin/env python3
"""Writes sim/data: what a Hub would send for the made-up home (snapshot, and the names set in the app)."""
import datetime, hashlib, json, pathlib
HOME, MEMBER = "home:sample", "membership:panel"
NOW = datetime.datetime(2026, 12, 25, 9, 41, tzinfo=datetime.timezone.utc)
at = lambda s: (NOW - datetime.timedelta(seconds=s)).strftime("%Y-%m-%dT%H:%M:%S.000Z")
sha = lambda s: hashlib.sha256(s.encode()).hexdigest()

def build(extras):
    areas, devices, states, area_names, device_names = [], [], [], [], []

    def device(area, slug, name, label, controls, age=60, offline=False, protocol="zigbee"):
        ident = f"device:{area}-{slug}"
        made = []
        for i, c0 in enumerate(controls):
            cid, title, role, value = c0["id"], c0["label"], c0["role"], c0.get("value")
            kind, writable, limits = c0["kind"], c0.get("writable", False), c0.get("limits")
            action, secure = kind == "momentary_action", role in ("security_lock", "lock_state")
            c = dict(schemaVersion=1, deviceId=ident, surfaceId=None, controlId=f"control:{cid}", label=title, group=None, sortOrder=i,
                     valueType="invoke" if action else "boolean" if isinstance(value, bool) else "option" if isinstance(value, str) else "number",
                     interactionKind=kind, semanticRole=role, readable=True, writable=writable, automatable=writable and not secure and not action,
                     observable=not action, idempotency="invoke_once" if action else "set_value" if writable else "none",
                     confirmationPolicy="matching_observation" if writable and not action else "none",
                     riskLevel="sensitive" if secure else "normal" if writable else "low", stepUpPolicy="required" if secure else "none",
                     expectedReportingIntervalSeconds=120, maxStateValiditySeconds=420, catalogRevision=1)
            if limits: c["constraints"] = limits
            made.append(c)
            if action: continue
            fresh = not offline and age < 420
            states.append(dict(deviceId=ident, controlId=c["controlId"], homeId=HOME, descriptorRevision=1, revision=1,
                observedAt=at(age) if fresh else None, receivedAt=at(age) if fresh else None, validUntil=at(age - 420) if fresh else None,
                quality="fresh" if fresh else "unavailable" if offline else "unknown", value=value if fresh else None,
                deviceAvailability="offline" if offline else "online",
                analyticsActivity=("on" if value else "off") if fresh and role == "power" else "unknown", stateEvidenceVersion=2,
                lastReported=dict(value=value, observedAt=at(age), receivedAt=at(age), observationId=sha(ident + cid), sourceKey=sha(ident),
                                  sourceGeneration=1, provenance="device_report"),
                evidence=dict(status="verified" if fresh else "device_offline" if offline else "expired",
                              guaranteeId="guarantee:sample" if fresh else None, policyRevision=3)))
        devices.append(dict(id=ident, homeId=HOME, managementClass="property_device", ownerMembershipId=None, lifecycle="installed",
            technicalLabel=protocol, customerLabel=label, areaIds=[f"area:{area}"], controls=made, descriptorRevision=1))
        device_names.append(dict(id=f"row:{area}-{slug}", osDeviceId=ident, inventoryRevision=1, descriptorRevision=1,
            managementClass="property_device", ownerMembershipId=None, areaIds=[f"area:{area}"], overrideName=name, customerLabel=label, canManage=False))

    def power(value=True):
        return dict(id="power", label="Power", role="power", kind="toggle", writable=True, value=value)

    def number(cid, title, role, value, lo, hi, step, unit, writable=True):
        return dict(id=cid, label=title, role=role, kind="slider" if writable else "read_only", writable=writable, value=value,
                    limits=dict(minimum=lo, maximum=hi, step=step, unit=unit))

    def reading(cid, title, role, value, unit=None):
        return dict(id=cid, label=title, role=role, kind="read_only", value=value, **({"limits": dict(unit=unit)} if unit else {}))

    def light(area, slug, name, on, level=None, mired=None, **k):
        c = [power(on)]
        if level is not None: c.append(number("brightness", "Brightness", "brightness", level, 0, 100, 1, "%"))
        if mired is not None: c.append(number("color_temp", "Colour temperature", "color", mired, 153, 500, 1, "mired"))
        device(area, slug, name, "Lights", c, **k)

    def heat(area, target, now, slug="radiator", name="Radiator", label="Radiators", **k):
        c = [dict(id="target", label="Target temperature", role="target_temperature", kind="thermostat", writable=True, value=target,
                  limits=dict(minimum=5, maximum=30, step=0.5, unit="\u00b0C")),
             reading("room", "Room temperature", "ambient_temperature", now, "\u00b0C")]
        if label == "Radiators":
            c.append(dict(id="demand", label="Running state", role="active_heat_demand", kind="read_only",
                          value="heat" if target > now + .2 else "idle", limits=dict(options=[dict(value=v, label=v) for v in ("idle", "heat")])))
        device(area, slug, name, label, c, **k)

    # the app's nine-room flat (ContentView.swift, -floorplan-realistic-debug)
    for slug, name in [("hall", "Hallway"), ("living", "Living Room"), ("kitchen", "Kitchen"), ("bed1", "Bedroom 1"), ("bed2", "Bedroom 2"),
                       ("bed3", "Bedroom 3"), ("bed4", "Bedroom 4"), ("bath1", "Bathroom"), ("bath2", "Ensuite")]:
        areas.append(dict(id=f"area:{slug}", homeId=HOME, originalName=name, overrideName=None, revision=1, lifecycle="active"))
        area_names.append(dict(areaId=f"area:{slug}", originalName=name, overrideName=None))
    light("living", "l1", "Ceiling light", True, 80, 292); light("living", "l2", "Lamp", False, 45, 431); heat("living", 22, 21.4, "r1")
    # kitchen: what the app's store pictures show (DinodiaControlsFixture.swift, -store-screenshots), plus the flat's boiler
    light("kitchen", "ceiling", "Ceiling lights", True); light("kitchen", "counter", "Counter lights", True)
    light("kitchen", "floor-lamp", "Floor lamp", False); light("kitchen", "reading", "Reading light", True, 45)
    heat("kitchen", 21, 19.5); heat("kitchen", 22, 20, "k2", "Boiler", "Boiler")
    heat("bed1", 20, 19.2, "b1"); light("bed1", "b2", "Bedside lamp", True, 20, 500)
    heat("bed2", 19, 18, "b3", offline=True, age=7200)
    heat("bed3", 21, 23.1, "b4")
    light("hall", "h1", "Hall light", True, 35, 396)
    device("hall", "h2", "Motion sensor", "Sensors", [reading("motion", "Motion", "state", False)])
    heat("bath1", 21, 24, "t1", "Towel radiator")

    if extras:      # not in the app's sample: one of every other kind, to see them work
        device("living", "plug", "Kettle plug", "Plug or switch", [power(False), reading("energy", "Energy", "unknown", 1.4, "kWh")])
        device("living", "blind", "Window blind", "Blinds", [number("position", "Position", "opening_percentage", 100, 0, 100, 1, "%")])
        device("living", "speaker", "Speaker", "Speakers", [power(True), number("volume", "Volume", "volume", 30, 0, 100, 1, "%")])
        device("bed4", "fan", "Fan", "Plug or switch", [power(False),
            dict(id="mode", label="Speed", role="operating_mode", kind="picker", writable=True, value="low",
                 limits=dict(options=[dict(value=v, label=v.title()) for v in ("low", "medium", "high")]))])
        device("bed4", "lock", "Front door", "Locks", [dict(id="lock", label="Lock", role="security_lock", kind="toggle", writable=True, value=True)])
        device("bed4", "climate", "Room sensor", "Sensors", [reading("temperature", "Temperature", "ambient_temperature", 20.6, "\u00b0C"),
            reading("humidity", "Humidity", "unknown", 48, "%")])
        device("bath2", "button", "Extractor", "Plug or switch", [power(False), dict(id="boost", label="Boost", role="unknown", kind="momentary_action", writable=True)])

    snapshot = dict(schemaVersion="dinodia.v1", homeId=HOME, streamId="stream:sample", sequence=100, generatedAt=at(0), revision=1,
                    data=dict(stateEvidenceVersion=2, areas=areas, devices=devices, states=states))
    names = dict(schemaVersion="dinodia.v1", ok=True, home=dict(id=HOME, postcode=""),
        membership=dict(membershipId=MEMBER, homeId=HOME, role="TENANT", status="ACTIVE", revision=1),
        areaAccess=[dict(areaId=a["id"]) for a in areas], areaOverrides=area_names, deviceOverrides=device_names,
        panel=dict(boilerAutomatic=False))    # not in the app's version: the panel needs it to lock the boiler
    out = pathlib.Path(__file__).parent.parent / ("sim/data/all-types" if extras else "sim/data")
    out.mkdir(parents=True, exist_ok=True)
    for name, data in (("snapshot", snapshot), ("names", names)):
        (out / f"{name}.json").write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n")

build(False); build(True)
