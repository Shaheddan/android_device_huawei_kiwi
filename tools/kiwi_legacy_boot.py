#!/usr/bin/env python3
"""Build a separate unsigned Kiwi image from an existing ramdisk and raw arm64 Image.
Run at the root of a Kiwi source tree. No signing, partition writes or OTA changes.
"""
import argparse, collections, hashlib, os, re, struct, subprocess as sp, tempfile
from pathlib import Path as P

def need(x,reason):
    if not x:raise ValueError(reason)
def sha(b):return hashlib.sha256(b).hexdigest()
def align(x,n):return (x+n-1)//n*n
def dtcheck(d):
    need(d[:4]==b'QCDT','No QCDT magic')
    v,n=struct.unpack_from('<II',d,4)
    words={1:5,2:6,3:10}.get(v,0)
    need(words and 0<n<=10000 and 12+words*4*n<=len(d),'Unexpected QCDT structure')
    keys=collections.Counter()
    offsets=set()
    for i in range(n):
        row=struct.unpack_from('<'+'I'*words,d,12+i*4*words)
        off,size=row[-2:]
        need(off>=12+4*words*n and off+size<=len(d) and size>=40,'Bad DT extent '+str(i))
        magic,total=struct.unpack_from('>II',d,off)
        need(magic==0xd00dfeed and 40<=total<=size,'Invalid flattened tree '+str(i))
        keys[row[:-2]]+=1
        offsets.add(off)
    print('QCDT v%d | %d entries, %d distinct blobs | %d bytes | %s'%(v,n,len(offsets),len(d),sha(d)[:16]))
    return keys
def bootid(k,r,s,d,mode):
    h=hashlib.sha1()
    blocks=[k,r,s]
    if mode=='legacy-dt':blocks.append(d)
    for part in blocks:
        h.update(part)
        h.update(struct.pack('<I',len(part)))
    return h.digest()
class Boot:
    def __init__(self,b):
        need(b[:8]==b'ANDROID!' and len(b)>=2048,'Expected legacy Android boot header')
        ks,self.ka,rs,self.ra,ss,self.sa,self.tags,self.page,ds,self.extra=struct.unpack_from('<10I',b,8)
        need(self.page in (2048,4096) and ks>0 and rs>0 and ds not in (1,2,3,4),'Unsupported image format')
        self.head=b[:self.page]
        self.parts=[]
        self.padding=[]
        pos=self.page
        for n in (ks,rs,ss,ds):
            end=pos+n
            nxt=align(end,self.page)
            need(nxt<=len(b),'Truncated boot image')
            self.parts.append(b[pos:end])
            self.padding.append(b[end:nxt])
            pos=nxt
        self.end=pos
        self.k,self.r,self.s,self.dt=self.parts
        self.tail=b[pos:]
        self.mode=next((m for m in ['legacy-dt','no-dt'] if bootid(*self.parts,m)==b[576:596]),None)
    def repack(self,k):
        need(self.mode and not self.s and self.dt,'Cannot reproduce original header ID or DT')
        need(k[56:60]==b'ARM\x64' and self.k[56:60]==k[56:60],'Expected raw arm64 images')
        need(self.ka+align(len(k),self.page)<=min(self.ra,self.tags),'Kernel load overlaps tags or ramdisk')
        header=bytearray(self.head)
        struct.pack_into('<I',header,8,len(k))
        header[576:596]=bootid(k,self.r,self.s,self.dt,self.mode)
        result=bytes(header)+k+bytes(align(len(k),self.page)-len(k))
        result+=b''.join(p+pad for p,pad in zip(self.parts[1:],self.padding[1:]))
        need(len(result)<=67108864,'Exceeds recovery partition')
        return result
def qcdt(d,blobs=None):
    need(d[:12]==struct.pack('<4sII',b'QCDT',2,276),'Expected Kiwi Qualcomm DT v2 with 276 entries')
    keys=dtcheck(d)
    chunks={}
    for i in range(276):
        off,n=struct.unpack_from('<II',d,12+i*24+16)
        need(off%2048==0 and n%2048==0 and off>=12+276*24,'Invalid DT alignment')
        if off in chunks:need(chunks[off]==n,'Inconsistent DT sizes')
        chunks[off]=n
    need(len(chunks)==46,'Expected 46 distinct DT blobs')
    end=0
    packed=[]
    for o,n in sorted(chunks.items()):
        need(o>=end,'Overlapping DT blobs')
        end=o+n
        packed.append(sha(d[o:end]))
    if blobs is not None:
        need(end==len(d),'Unexpected trailing data in generated DT')
        # This version of dtbTool adds a complete page for an aligned input.
        expect=[sha(b+bytes(2048-len(b)%2048)) for b in blobs]
        need(sorted(packed)==sorted(expect),'Packed DT payloads differ from source blobs')
    return keys
def gettable(top, obj, out):
    root=obj/'arch/arm64/boot/dts'
    manifest=top/'kernel/huawei/kiwi/arch/arm/boot/dts/qcom/Makefile'
    names=sorted(set(re.findall(r'huawei_kiw_[A-Za-z0-9._-]+\.dtb\b',manifest.read_text())))
    need(len(names)==46,'Expected exactly 46 Kiwi filenames')
    folder=out/'dtbs'
    folder.mkdir()
    blobs=[]
    origins=collections.Counter()
    for name in names:
        matches=[q for q in (root/name,root/'qcom'/name) if q.is_file() and not q.is_symlink()]
        need(matches,'DTB missing '+name)
        b=matches[0].read_bytes()
        need(all(p.read_bytes()==b for p in matches),'Conflicting copies of '+name)
        need(len(b)>=40 and b[:4]==b'\xd0\x0d\xfe\xed' and 40<=struct.unpack_from('>I',b,4)[0]<=len(b),'Malformed DTB '+name)
        origins[str(matches[0].parent)]+=1
        (folder/name).write_bytes(b)
        blobs.append(b)
    print('Staged all 46 freshly compiled DTBs',dict(origins))
    tool=top/'system/tools/dtbtool/dtbtool.c'
    need(sp.check_output(['git','hash-object','--no-filters',tool],text=True).strip()=='08a1b8ac219a88cb107c6ce3a0a61e550f85b63c','Unexpected dtbtool source')
    dtc=obj/'scripts/dtc/dtc'
    need(dtc.is_file() and os.access(dtc,os.X_OK),'No dtc from the isolated kernel build')
    binary=out/'dtbToolLineage'
    dt=out/'dt.img'
    sp.run(['gcc','-O2','-std=gnu11',tool,'-o',binary],check=True)
    with (out/'dttool.log').open('wb') as log:
        proc=sp.run([binary,'-2','-s','2048','-p',str(dtc.parent)+'/', '-o',dt,str(folder)+'/'],stdout=log,stderr=sp.STDOUT,timeout=240)
    if proc.returncode or not dt.exists():
        print((out/'dttool.log').read_text(errors='replace')[-1300:])
        raise ValueError('dtbTool failed. See '+str(out/'dttool.log'))
    d=dt.read_bytes()
    qcdt(d,blobs)
    need(sha(d)=='63c5ebab19f3a55c7d9354e7b9868ad0a4bae894889cdea1dba444ceab8dee67',
         'Different DT table. Review the board IDs and payloads before changing the reference.')
    return d

def makeboot(o,k,dt):
    need(o.mode=='no-dt' and not o.tail and not o.dt and not o.s and o.page==2048,
         'Expected the original A16 boot layout')
    need((o.ka,o.ra,o.tags)==(0x80008000,0x81000000,0x80000100),'Unexpected addresses')
    # Preserve the OTA header, including command line, OS version and addresses.
    head=bytearray(o.head)
    struct.pack_into('<I',head,8,len(k))
    struct.pack_into('<I',head,40,len(dt))
    head[576:596]=bootid(k,o.r,b'',dt,'legacy-dt')
    data=bytes(head)+b''.join(b+bytes(align(len(b),o.page)-len(b)) for b in (k,o.r,dt))
    result=Boot(data)
    need(len(data)<=67108864 and not result.tail and result.mode=='legacy-dt','Boot image size or checksum failure')
    need(result.parts==[k,o.r,b'',dt],'Boot payload verification failed')
    need(all(i in range(8,12) or i in range(40,44) or i in range(576,596) or a==b for i,(a,b) in enumerate(zip(o.head,result.head))),'Unexpected boot header change')
    return data

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode',choices=['boot','twrp'])
    parser.add_argument('original',type=P)
    parser.add_argument('obj',type=P,help='Kernel output directory with Image, compiled DTBs and dtc')
    parser.add_argument('output',type=P)
    args=parser.parse_args()
    need(not args.output.exists() and not args.output.is_symlink(),'Choose a new output file')
    need(args.original.is_file() and args.original.stat().st_size<=67108864,'Expected a Kiwi image file')
    original=args.original.read_bytes()
    obj=args.obj.resolve()
    k=(obj/'arch/arm64/boot/Image').read_bytes()
    need(k[56:60]==b'ARMd' and b'Linux version 3.10.108-eureka-next' in k,'Wrong kernel')
    o=Boot(original)
    if args.mode=='twrp':
        need(sha(original)=='1c99a7b8c4ee5cdb3eb1beb3a12abfe9c17cfc66df8c7748dd98b4b34aa2ae6a',
             'Expected the original 64 MiB Kiwi recovery dump')
        qcdt(o.dt)
        data=o.repack(k)
        need(Boot(data).repack(o.k)==original[:o.end],'Recovery round trip failed')
    else:
        need(o.k[56:60]==b'ARMd' and b'Linux version 3.10.108-eureka-next' in o.k,
             'Expected Kiwi boot kernel')
        with tempfile.TemporaryDirectory() as work:
            data=makeboot(o,k,gettable(P.cwd(),obj,P(work)))
    result=Boot(data)
    need(result.mode=='legacy-dt' and not result.tail and result.k==k and result.r==o.r,
         'Image verification failed')
    with args.output.open('xb') as f:
        f.write(data)
    need(args.output.read_bytes()==data,'Write verification failed')
    print(sha(data),args.output)

if __name__=='__main__':
    main()
