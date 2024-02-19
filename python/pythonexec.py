def input_lines(n_lines):
    text = ""
    while n_lines > 0:
        line = input()
        text += line
        text += '\n'
        n_lines -= 1
    return text
    
def input_source():

    # crude parser to get number of lines of python code from header
    import re
    headex = "#HyperVM: 0.0.0\n#Language: Python3\n#N-Lines: ([0-9]+)\n#\n"
    header = input_lines(4)
    match = re.fullmatch(headex, header)
    if match == None:
       raise Exception("need header:\n" + headex)
    n_lines = int(match[1])

    # create source string from input lines
    return input_lines(n_lines)

try:
   
    # compile source to bytecode first to fail faster
    source = input_source()
    code = compile(source, 'exec', 'exec')

    # on your mark, get set, go ...
    exec(code)

except EOFError:
    pass
