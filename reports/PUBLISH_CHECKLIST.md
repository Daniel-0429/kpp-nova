# Publish checklist — do these before making the repo public

The current git history contains Amazon firmware-derived files (jars, HBC
bundles, the V2 binary) under `worktmp/`, committed across ~40 commits.
Deleting them in a new commit is NOT enough for publishing: the blobs stay in
history.  Two clean options:

## Option 1 (recommended): squash-publish

Create a fresh repository containing only the final tree, no history:

```sh
cd ~/workspace/opencode/ReactUI_on_K7
git archive HEAD | mkdir -p /tmp/publish && tar -x -C /tmp/publish -f -
cd /tmp/publish
# verify no firmware content:
find . -name '*.jar' -o -name '*.hbc' -o -name '*.bin' -o -name 'KPPMainAppV2' -o -name '*.so.6*'
# init fresh repo, push
git init && git add -A && git commit -m "ReactUI on Kindle: 5.16 UI on 5.12"
git remote add origin <new-repo-url> && git push -u origin main
```

Pros: zero risk, the public repo has one clean commit.
Cons: no development history.

## Option 2: history rewrite (keep history)

```sh
git clone --no-local . /tmp/rewrite && cd /tmp/rewrite
git filter-repo --path worktmp --invert-paths \
                --path keys --invert-paths \
                --path firmware --invert-paths \
                --path extract --invert-paths
git gc --aggressive
# then re-verify every remaining commit for firmware blobs before pushing
```

Requires `git-filter-repo`; the result keeps commit history but must be
re-audited commit-by-commit (`git log --all --stat | grep -E '\.jar|\.hbc'`).

## Either way, final grep before push

```sh
find . -path ./.git -prune -o -type f \( -name '*.jar' -o -name '*.hbc' \
     -o -name '*.azw3' -o -name '*.bin' -o -name '*.img' \
     -o -name 'KPPMainAppV2' \) -print   # expect: nothing
grep -rla 'amazonaws\|kindlemodding.*secret\|BEGIN OPENSSH PRIVATE KEY' . --exclude-dir=.git  # expect: nothing
ls keys/ 2>/dev/null                                   # expect: nothing
```

## Repo contents (what IS published)

```
README.md               install guide
STATE.md                full engineering history (§2.40–3.9)
device/*.sh             all runtime scripts (start/stop/extract/watchers)
device/reader_chrome_516.json   chrome payload template (layout data)
device/kpp_extract.sh   user-side firmware extraction (the legal path)
tools/*.c tools/Makefile  source for every helper (lipcfake, xhotspots, ...)
tools/javap_lite.py tools/jar_compat.py   analysis utilities
reports/*.md            findings + open-source notes
```

Compiled ARM binaries are .gitignored — rebuild from `tools/Makefile`
(`zig cc -target arm-linux-gnueabi.2.20`).

NOT published: Amazon jars/binaries/HBC bundles (extraction script instead),
SSH keys, firmware images, KOReader-related third-party code.
