# Extracts original game functions from the decompilation so the simulation runs the real code.
import re,sys
src,out=sys.argv[1],sys.argv[2]
k=open(src+'/src/code/z_kankyo.c').read(); s=open(src+'/src/code/z_sram_NES.c').read()
def fn(text,name):
    m=re.search(r'^[\w\* ]+\b'+name+r'\([^;{]*\)\s*\{',text,re.M); e=text.index('\n}\n',m.start())
    return text[m.start():e+3]
open(out,'w').write('#include "global.h"\nu8 sEnvIsTimeStopped;\n'+fn(k,'Environment_UpdateTime')+fn(s,'Sram_IncrementDay'))
