POST thru.py HTTP/1.1
content-type: application/x-hypc-python


while True:
    try:
        line = input()
    except EOFError:
        break
    print(line)
