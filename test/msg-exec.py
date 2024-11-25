#POST msg-exec.py HTTP/1.1
#content-type: application/x-hypc-python


class MsgHeader:
    def __init__(self, id, src, dst, nlines):
        MsgHeader.id = id
        MsgHeader.src = src
        MsgHeader.dst = dst
        MsgHeader.nlines = nlines
    def print():
        print("MsgHeader(id="+str(MsgHeader.id)+", src="+str(MsgHeader.src)+", dst="+str(MsgHeader.dst)+", nlines="+str(MsgHeader.nlines)+")")

while True:
    try:
        header = input()
    except:
        break
    eval(header)
    code = ''
    n = MsgHeader.nlines
    for i in range(n):
        code += input() + '\n'
    if (code):
        exec(code)
