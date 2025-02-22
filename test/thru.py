POST thru.py HTTP/1.1
content-type: application/x-hyper-python


while True:
    try:
        line = input()
    except EOFError:
        break
    print(line)
