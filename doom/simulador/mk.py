# tiny script maker: "t KEY[:hold]" or "t shot x"
import sys
out=[]
for l in sys.stdin:
    p=l.split()
    if not p: continue
    t=float(p[0])
    if p[1] in('shot','end','peek','poke'): out.append((t,' '.join(p[1:]))); continue
    k,_,h=p[1].partition(':'); h=float(h or 80)
    out+= [(t,'down '+k),(t+h,'up '+k)]
for t,s in sorted(out,key=lambda x:x[0]): print(t,s, '' if ' ' in s else 'x')
