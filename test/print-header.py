POST print-header.py HTTP/1.1
content-type: application/x-hyper-python
content-length: -1


class HyperVM:
   Header = {}
HyperVM.Header = \
{  "HyperVM": "0.0.0",
   "src": "lusr/0",
   "dst": "node/0/vm/hyper-python/print-header.py"
}
print(HyperVM.Header)
