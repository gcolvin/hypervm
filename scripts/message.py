class Header:
    def __init__(self, id, src, dst, nlines):
        Header.id = id
        Header.src = src
        Header.dst = dst
        Header.nlines = nlines
    def print():
        print('Header(id='+str(Header.id)+', src='+str(Header.src)+', dst='+str(Header.dst)+', nlines='+str(Header.nlines)+')')

def execute():
    while True:
        try:
            header = input()
        except EOFError:
            break;
        eval(header)
        code = ''
        n = Header.nlines
        for i in range(n):
            code += input() + '\n'
        if code:
            exec(code)
