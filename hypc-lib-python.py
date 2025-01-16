# creates global variables from arguments
def Header(len:0, v:0, id:0, from:0, to:0):
   globals['len'] = len
   globals['v'] = v
   globals['id'] = id
   globals['from'] = from
   globals['to'] = to

# creates a message as "Header(...)  <code>"
def Message(<code>, id:0, from:0, to:0, len:0, v=0):
   message = "Header("len":" + len(code) + ",v:" + v + ",id:" + id + ",from:" + from + ",to:" + to
   message = message + ",\n\n" + code
   return message
