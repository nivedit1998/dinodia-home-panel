#!/usr/bin/env python3
"""Writes sim/data: what a Hub would send for the made-up home (snapshot, and the names set in the app)."""
import datetime, hashlib, json, pathlib
HOME, MEMBER = "home:sample", "membership:panel"
NOW = datetime.datetime(2026, 12, 25, 9, 41, tzinfo=datetime.timezone.utc)
at = lambda s: (NOW - datetime.timedelta(seconds=s)).strftime("%Y-%m-%dT%H:%M:%S.000Z")
sha = lambda s: hashlib.sha256(s.encode()).hexdigest()
areas, devices, states, area_names, device_names = [], [], [], [], []

def device(area, slug, name, label, controls, age=60, offline=False):
    ident = f"device:{area}-{slug}"
    made = []
    for i, (cid, title, role, kind, writable, value, limits) in enumerate(controls):
        c = dict(schemaVersion=1, deviceId=ident, surfaceId=None, controlId=f"control:{cid}", label=title, group=None, sortOrder=i,
                 valueType="boolean" if isinstance(value, bool) else "option" if isinstance(value, str) else "number",
                 interactionKind=kind, semanticRole=role, readable=True, writable=writable, automatable=writable, observable=True,
                 idempotency="set_value" if writable else "none", confirmationPolicy="matching_observation" if writable else "none",
                 riskLevel="normal" if writable else "low", stepUpPolicy="none", expectedReportingIntervalSeconds=120,
                 maxStateValiditySeconds=420, catalogRevision=1)
        if limits: c["constraints"] = limits
        made.append(c)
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
        technicalLabel="zigbee", customerLabel=label, areaIds=[f"area:{area}"], controls=made, descriptorRevision=1))
    device_names.append(dict(id=f"row:{area}-{slug}", osDeviceId=ident, inventoryRevision=1, descriptorRevision=1,
        managementClass="property_device", ownerMembershipId=None, areaIds=[f"area:{area}"], overrideName=name, customerLabel=label, canManage=False))

def light(area, slug, name, on, level=None, mired=None, **k):
    c = [("power", "Power", "power", "toggle", True, on, None)]
    if level is not None: c.append(("brightness", "Brightness", "brightness", "slider", True, level, dict(minimum=0, maximum=100, step=1, unit="%")))
    if mired is not None: c.append(("color_temp", "Colour temperature", "color", "slider", True, mired, dict(minimum=153, maximum=500, step=1, unit="mired")))
    device(area, slug, name, "Lights", c, **k)

def heat(area, target, now, slug="radiator", name="Radiator", label="Radiators", **k):
    c = [("target", "Target temperature", "target_temperature", "thermostat", True, target, dict(minimum=5, maximum=30, step=0.5, unit="°C")),
         ("room", "Room temperature", "ambient_temperature", "read_only", False, now, dict(unit="°C"))]
    if label == "Radiators":
        c.append(("demand", "Running state", "active_heat_demand", "read_only", False, "heat" if target > now + .2 else "idle",
                  dict(options=[dict(value=v, label=v) for v in ("idle", "heat")])))
    device(area, slug, name, label, c, **k)

for slug, name in [("living", "Living room"), ("kitchen", "Kitchen"), ("bathroom", "Bathroom"), ("hallway", "Hallway"), ("bedroom", "Bedroom"),
                   ("main-bedroom", "Main bedroom"), ("study", "Study"), ("landing", "Landing")]:   # the lodger's room is not sent to this panel
    areas.append(dict(id=f"area:{slug}", homeId=HOME, originalName=name, overrideName=None, revision=1, lifecycle="active"))
    area_names.append(dict(areaId=f"area:{slug}", originalName=name, overrideName=None))
light("living", "ceiling", "Ceiling", True, 80, 292); light("living", "lamp", "Floor lamp", False, 45, 431); heat("living", 21.5, 20.5)
light("kitchen", "ceiling", "Ceiling", True, 100, 222); light("kitchen", "worktop", "Worktop", False, 60); heat("kitchen", 20, 20.5)
heat("kitchen", 22, 20, "boiler", "Boiler", "Boiler")
light("bathroom", "ceiling", "Ceiling", False); heat("bathroom", 21, 21)
light("hallway", "ceiling", "Ceiling", True, 35, 396); heat("hallway", 18, 19)
light("bedroom", "ceiling", "Ceiling", False, 70, 361); light("bedroom", "bedside", "Bedside", True, 20, 500)
light("bedroom", "wardrobe", "Wardrobe", False, offline=True, age=7200); heat("bedroom", 19, 18.5)
light("main-bedroom", "ceiling", "Ceiling", False, 70, 327); light("main-bedroom", "bedside", "Bedside", False, 30, 465); heat("main-bedroom", 18, 19.5)
light("study", "desk", "Desk lamp", True, 90, 188); heat("study", 18, 19, age=4500)
light("landing", "ceiling", "Ceiling light", True)

snapshot = dict(schemaVersion="dinodia.v1", homeId=HOME, streamId="stream:sample", sequence=100, generatedAt=at(0), revision=1,
                data=dict(stateEvidenceVersion=2, areas=areas, devices=devices, states=states))
names = dict(schemaVersion="dinodia.v1", ok=True, home=dict(id=HOME, postcode=""),
    membership=dict(membershipId=MEMBER, homeId=HOME, role="TENANT", status="ACTIVE", revision=1),
    areaAccess=[dict(areaId=a["id"]) for a in areas], areaOverrides=area_names, deviceOverrides=device_names,
    panel=dict(boilerAutomatic=False))    # not in the app's version: the panel needs it to lock the boiler
out = pathlib.Path(__file__).parent.parent / "sim/data"
for name, data in (("snapshot", snapshot), ("names", names)):
    (out / f"{name}.json").write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n")
