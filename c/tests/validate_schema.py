import json, sys, glob
try:
    import jsonschema
except ImportError:
    print("jsonschema not installed: pip install jsonschema", file=sys.stderr)
    sys.exit(2)

schema = json.load(open(sys.argv[1], encoding="utf-8"))
files = [f for pattern in sys.argv[2:] for f in glob.glob(pattern)]
if not files:
    print("no files to validate", file=sys.stderr)
    sys.exit(1)
failed = 0
for path in files:
    try:
        jsonschema.validate(json.load(open(path, encoding="utf-8")), schema)
        print("ok   ", path)
    except (jsonschema.ValidationError, json.JSONDecodeError) as e:
        print("FAIL ", path, "-", str(e).splitlines()[0])
        failed += 1
sys.exit(1 if failed else 0)
