import pycurl
import sys
print(sys.argv)
crl = pycurl.Curl()
crl.setopt(crl.URL,sys.argv[1])
crl.setopt(crl.CUSTOMREQUEST, sys.argv[2])
crl.perform()
crl.close()
