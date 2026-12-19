# Builds src/data.txt from the open-source Yahoo! KeyKey and McBopomofo data.
# usage: python3 tools/gendata.py <YahooKeyKey-Source dir> <McBopomofo dir>
#   Yahoo! KeyKey source: https://github.com/yahoo/KeyKey (BSD)
#   McBopomofo:           https://github.com/openvanilla/McBopomofo (MIT)
import re, collections, sys, os
K=os.path.join(sys.argv[1], '')
MCB=sys.argv[2]
out=[]
def ok(ch):
    return len(ch)==1 and ord(ch)<0x10000 and not (0xE000<=ord(ch)<=0xF8FF) and not (0xD800<=ord(ch)<=0xDFFF)
# bpmf (Yahoo order, bpmf-ext.cin)
tab=collections.OrderedDict(); inside=False
for line in open(K+'DataTables/bpmf-ext.cin',encoding='utf-8'):
    line=line.rstrip('\n')
    if line.startswith('%chardef'):
        inside='begin' in line; continue
    if not inside or not line or line.startswith('#'): continue
    p=line.split()
    if len(p)!=2: continue
    k,v=p
    if not ok(v): continue
    lst=tab.setdefault(k,[])
    if v not in lst: lst.append(v)
for k,v in tab.items(): out.append('B\t%s\t%s'%(k,''.join(v)))
nb=len(tab)
# punctuation
pt=collections.OrderedDict(); inside=False
for line in open(K+'DataTables/bpmf-punctuations.cin',encoding='utf-8'):
    line=line.rstrip('\n')
    if line.startswith('%chardef'):
        inside='begin' in line; continue
    if not inside or not line or line.startswith('#'): continue
    p=line.split(None,1)
    if len(p)!=2: continue
    lst=pt.setdefault(p[0],[])
    if p[1] not in lst: lst.append(p[1].strip())
for k,v in pt.items(): out.append('P\t%s\t%s'%(k,' '.join(v)))
# associated phrases keyed by head char (McBopomofo open data, MIT)
g=collections.defaultdict(dict)
for line in open(os.path.join(MCB,'Source/Data/associated-phrases-v2.txt'),encoding='utf-8'):
    if line.startswith('#') or not line.strip(): continue
    body,score=line.rstrip('\n').rsplit(' ',1)
    parts=body.split('-')
    if len(parts)<4 or len(parts)%2: continue
    vals,reads=parts[0::2],parts[1::2]
    if any(r.startswith('_') for r in reads) or any(len(v)!=1 for v in vals): continue
    c=''.join(vals[1:]); s=float(score); d=g[vals[0]]
    if c not in d or d[c]<s: d[c]=s
for h,d in g.items():
    lst=[c for c,s in sorted(d.items(), key=lambda x:-x[1])][:45]
    out.append('A\t%s\t%s'%(h,','.join(lst)))
# TC->SC
src=open(K+'ModulePackages/OVOFHanConvert/VXHCTC2SCTable.c',encoding='utf-8',errors='ignore').read()
nums=[int(x,16) for x in re.findall(r'0x([0-9a-fA-F]{4})\b',src)]
pairs=''.join(chr(a)+chr(b) for a,b in zip(nums[0::2],nums[1::2]) if a>=0x3400)
out.append('T\t'+pairs)
import plistlib
EXTRA_COMMON = ("， 。 、 ？ ！ ： ； … — ～ ‧ ・ 「 」 『 』 （ ） 《 》 〈 〉 【 】 〔 〕 “ ” ‘ ’ "
 "★ ☆ ♥ ♡ ● ○ ◎ ◆ ◇ ■ □ ▲ △ ▼ ▽ ※ § → ← ↑ ↓ ✓ ✔ ✗ ① ② ③ "
 "＄ ％ ＠ ＃ ＆ ＋ － × ÷ ＝ ≦ ≧ √ ℃ ° ♪ ☀ ☎ ✉ ￥")
EXTRA_SPECIAL = ("♥ ♡ ❤ ♠ ♤ ♣ ♧ ♦ ♢ ♪ ♫ ♩ ♬ ♭ ♮ ♯ ☀ ☼ ☁ ☂ ☃ ☄ ☾ ☽ ❄ ❅ ❆ ☎ ☏ ✆ ✉ ✂ ✄ ✎ ✏ ✐ ✑ ✒ ⌚ ⌛ "
 "✓ ✔ ✗ ✘ ✕ ✖ ☑ ☒ ☐ ✚ ✛ ✜ ✝ ✞ ✟ ✠ ✡ ☪ ☯ ☮ ☸ ☢ ☣ ⚠ ⚡ ♨ ☠ ☤ ⚓ ⚔ ⚖ ⚙ ⚜ ⚑ ⚐ "
 "☺ ☻ ☹ ☜ ☞ ☝ ☟ ☚ ☛ ✌ ✍ ♔ ♕ ♖ ♗ ♘ ♙ ♚ ♛ ♜ ♝ ♞ ♟ ⚀ ⚁ ⚂ ⚃ ⚄ ⚅ "
 "◐ ◑ ◒ ◓ ◔ ◕ ◖ ◗ ◈ ▣ ▤ ▥ ▦ ▧ ▨ ▩ ◘ ◙ ◚ ◛ ⊗ ⊘ ⊚ ⊛ ⊞ ⊟ ⊠ ⊡ • ◦ ‣ ⁂ ⁑ ※ † ‡ ¶ § © ® ™ ℠ № ℗ ⌘ ⌥ ⌫ ⏎ ⌂ ∞ "
 "✿ ❀ ❁ ✾ ❃ ❇ ❈ ❊ ✤ ✥ ❖ ☘ ♲ ♻ ♿ ⚥ ⚢ ⚣ ⚤")
EXTRA_CATS = [
 ("箭頭", "← ↑ → ↓ ↔ ↕ ↖ ↗ ↘ ↙ ⇐ ⇑ ⇒ ⇓ ⇔ ⇕ ⇦ ⇧ ⇨ ⇩ ➔ ➜ ➤ ➡ ⬅ ⬆ ⬇ ↩ ↪ ↰ ↱ ↲ ↳ ↵ ↶ ↷ ↺ ↻ ⇄ ⇅ ⇆ ▶ ◀ ▷ ◁ ► ◄ ▲ ▼ △ ▽"),
 ("星號圖形", "★ ☆ ✦ ✧ ✩ ✪ ✫ ✬ ✭ ✮ ✯ ✰ ✱ ✲ ✳ ✴ ✵ ✶ ✷ ✸ ✹ ✺ ❂ ❉ ❋ ● ○ ◎ ◉ ◌ ◍ ◯ ■ □ ▢ ▪ ▫ ◆ ◇ ❖ ◊ ▲ △ ▼ ▽ ◢ ◣ ◤ ◥ ❤ ❥ ❦ ❧ ☙ ✿ ❀ ❁ ✾ ✽ ❃"),
 ("數字序號", "① ② ③ ④ ⑤ ⑥ ⑦ ⑧ ⑨ ⑩ ⑪ ⑫ ⑬ ⑭ ⑮ ⑯ ⑰ ⑱ ⑲ ⑳ ⑴ ⑵ ⑶ ⑷ ⑸ ⑹ ⑺ ⑻ ⑼ ⑽ ⒈ ⒉ ⒊ ⒋ ⒌ ⒍ ⒎ ⒏ ⒐ ⒑ Ⅰ Ⅱ Ⅲ Ⅳ Ⅴ Ⅵ Ⅶ Ⅷ Ⅸ Ⅹ Ⅺ Ⅻ ⅰ ⅱ ⅲ ⅳ ⅴ ⅵ ⅶ ⅷ ⅸ ⅹ ㈠ ㈡ ㈢ ㈣ ㈤ ㈥ ㈦ ㈧ ㈨ ㈩ ㊀ ㊁ ㊂ ㊃ ㊄ ㊅ ㊆ ㊇ ㊈ ㊉ ½ ⅓ ⅔ ¼ ¾ ⁰ ¹ ² ³ ⁴ ⁵ ⁶ ⁷ ⁸ ⁹ ₀ ₁ ₂ ₃ ₄ ₅ ₆ ₇ ₈ ₉"),
 ("星座天文", "♈ ♉ ♊ ♋ ♌ ♍ ♎ ♏ ♐ ♑ ♒ ♓ ☉ ☽ ☾ ☿ ♀ ♁ ♂ ♃ ♄ ♅ ♆ ♇ ☄ ★ ☆ ✦ ✧ ☀ ☼ ☁ ☂ ☃ ❄ ⚡"),
 ("圈字符號", "㊀ ㊁ ㊂ ㊃ ㊄ ㊅ ㊆ ㊇ ㊈ ㊉ ㊊ ㊋ ㊌ ㊍ ㊎ ㊏ ㊐ ㊑ ㊒ ㊓ ㊔ ㊕ ㊖ ㊗ ㊘ ㊙ ㊚ ㊛ ㊜ ㊝ ㊞ ㊟ ㊠ ㊡ ㊢ ㊣ ㊤ ㊥ ㊦ ㊧ ㊨ ㊩ ㊪ ㊫ ㊬ ㊭ ㊮ ㊯ ㊰ ㈪ ㈫ ㈬ ㈭ ㈮ ㈯ ㈰ ㈱ ㈲ ㈳ ㈴ ㈵ ㈶ ㈷ ㈸ ㈹ ㈺ ㈻ ㈼ ㈽ ㈾ ㈿ ㉀ ㉁ ㉂ ㉃ Ⓐ Ⓑ Ⓒ Ⓓ Ⓔ Ⓕ Ⓖ Ⓗ Ⓘ Ⓙ Ⓚ Ⓛ Ⓜ Ⓝ Ⓞ Ⓟ Ⓠ Ⓡ Ⓢ Ⓣ Ⓤ Ⓥ Ⓦ Ⓧ Ⓨ Ⓩ ⓐ ⓑ ⓒ ⓓ ⓔ ⓕ ⓖ ⓗ ⓘ ⓙ ⓚ ⓛ ⓜ ⓝ ⓞ ⓟ ⓠ ⓡ ⓢ ⓣ ⓤ ⓥ ⓦ ⓧ ⓨ ⓩ"),
 ("單位貨幣", "℃ ℉ ° ′ ″ ％ ‰ ㎜ ㎝ ㎞ ㎡ ㎥ ㎎ ㎏ ㏄ ㎖ ㎗ ㎘ ㎐ ㎑ ㎒ ㎓ ㏕ ㏎ ㏑ ㏒ Ω μ ＄ ￥ € £ ￠ ₩ ฿ ₫ ₱ ₹ ¤ ㊣ ㈱ ℡ № ™ © ®"),
]
cm=plistlib.load(open(K+'Distributions/Takao/OnlineData/CannedMessages.plist','rb'))
ncat=0
for c in cm['CannedMessages']:
    if c.get('IsSymbolButtonList') and c.get('Buttons'):
        btn=[b for b in c['Buttons'] if b.strip()]
        name=c['Name']['zh_TW']
        if name=='常用符號':
            for x in EXTRA_COMMON.split():
                if x not in btn: btn.append(x)
        if name=='特殊符號':
            for x in EXTRA_SPECIAL.split():
                if x not in btn: btn.append(x)
        out.append('Y\t%s\t%s'%(name,' '.join(btn))); ncat+=1
        if name=='特殊符號':
            for n2,v2 in EXTRA_CATS:
                out.append('Y\t%s\t%s'%(n2,' '.join(v2.split()))); ncat+=1
print('symbol categories',ncat)
open('src/data.txt','w',encoding='utf-8',newline='\n').write('\n'.join(out)+'\n')
print('bpmf keys',nb,'punct keys',len(pt),'assoc heads',len(g),'tc2sc',len(pairs)//2)
print(''.join(tab['2u04'][:12]), '|', ','.join(sorted(g['配'].items(),key=lambda x:-x[1])[i][0] for i in range(6)), '|', pairs[:10])
print(pt['_punctuation_list'][:8], [k for k in tab if len(k)==1][:5], 'su3' in tab, tab.get('5')[:3])
