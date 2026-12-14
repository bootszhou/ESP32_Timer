import zipfile, os
os.makedirs("hw_imgs", exist_ok=True)
with zipfile.ZipFile("硬件说明.docx") as z:
    for n in z.namelist():
        if n.startswith("word/media/") and not n.endswith("/"):
            base = os.path.basename(n)
            if not base:
                continue
            data = z.read(n)
            out = os.path.join("hw_imgs", base)
            with open(out, "wb") as f:
                f.write(data)
            print(out, len(data))
