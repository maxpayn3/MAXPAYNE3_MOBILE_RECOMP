import re,glob,collections
fre=re.compile(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)')
# PM4 type-3 headers built with lis (0xC0xx) + ori (opcode<<8): opcode table of interest
ops={0x22:'DRAW_INDX',0x36:'DRAW_INDX_2',0x2D:'SET_CONSTANT',0x2F:'LOAD_ALU_CONSTANT',0x3C:'WAIT_REG_MEM',0x46:'EVENT_WRITE',0x58:'EVENT_WRITE_SHD',0x5B:'EVENT_WRITE_ZPD',0x25:'IM_LOAD',0x27:'IM_LOAD_IMMEDIATE',0x3F:'COND_WRITE',0x48:'ME_INIT'}
hits=collections.defaultdict(collections.Counter); cur=None
lis=re.compile(r'// lis r(\d+),(-?\d+)')
ori=re.compile(r'// (?:ori|addi) r(\d+),r(\d+),(-?\d+)')
lastlis={}
for f in sorted(glob.glob('mp3_recomp.*.cpp')):
    for line in open(f,errors='replace'):
        m=fre.match(line)
        if m: cur=m.group(1); lastlis={}; continue
        m=lis.search(line)
        if m:
            v=int(m.group(2))&0xFFFF; lastlis[m.group(1)]=v; continue
        m=ori.search(line)
        if m and m.group(2) in lastlis:
            hi=lastlis[m.group(2)]; lo=int(m.group(3))&0xFFFF
            if hi>>8==0xC0 and (lo&0xFF)==0 and (lo>>8) in ops:
                hits[cur][ops[lo>>8]]+=1
for fn in sorted(hits):
    a=int(fn[4:],16)
    print(fn, dict(hits[fn]))
