import re,glob,sys,collections
# map: function -> list of imports/calls; build call graph from generated C
fre=re.compile(r'^DEFINE_REX_FUNC\((\w+)\)')
cre=re.compile(r'\b(__imp__\w+|sub_[0-9A-F]{8})\(ctx, base\)')
calls=collections.defaultdict(set); cur=None
for f in sorted(glob.glob('mp3_recomp.*.cpp')):
    for line in open(f,errors='replace'):
        m=fre.match(line)
        if m: cur=m.group(1); continue
        if cur:
            for c in cre.findall(line): calls[cur].add(c)
import pickle; pickle.dump(dict(calls),open('/tmp/mp3calls.pkl','wb'))
print(len(calls))
