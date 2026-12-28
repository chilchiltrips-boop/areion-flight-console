import sys, zipfile
from pathlib import Path
root=Path(__file__).resolve().parent.parent/'firmware'/'D4'
with zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED) as archive:
    for folder in ['Arduino','Python']:
        for p in sorted((root/folder).rglob('*')):
            if p.is_file() and p.name!='AreionD4Secrets.h' and '__pycache__' not in p.parts:
                archive.write(p,p.relative_to(root))
    archive.write(root/'README.md','README.md')
