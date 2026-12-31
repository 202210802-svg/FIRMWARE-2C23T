import sys
from PIL import Image
a=[Image.open(f+'.ppm') for f in sys.argv[2:]]
n=len(a);c=min(3,n);r=(n+c-1)//c
o=Image.new('RGB',(325*c,245*r),'magenta')
for i,m in enumerate(a):o.paste(m,(325*(i%c),245*(i//c)))
o.save(sys.argv[1])
