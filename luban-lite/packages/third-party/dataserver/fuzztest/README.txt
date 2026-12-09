For fuzz testing d211adasweb, perform the following steps:

- Switch to d211adasweb root directory
- make clean

First fuzz target: vary URI for HTTP1 server
- make WITH_ALL=1 TEST_FUZZ=1
- mv d211adasweb d211adasweb_fuzz1
- sudo ./d211adasweb_fuzz1 -max_len=2048 fuzztest/url/

Second fuzz target: vary HTTP1 request for HTTP1 server
- make WITH_ALL=1 TEST_FUZZ=2
- mv d211adasweb d211adasweb_fuzz2
- sudo ./d211adasweb_fuzz2 -max_len=2048 -dict=fuzztest/http1.dict fuzztest/http1/

Third fuzz target: vary HTTP1 response for HTTP1 client API
- make WITH_ALL=1 TEST_FUZZ=3
- mv d211adasweb d211adasweb_fuzz3
- sudo ./d211adasweb_fuzz3 -max_len=2048 -dict=fuzztest/http1.dict fuzztest/http1c/



Open issues:
 * Need "sudo" for container? (ASAN seems to needs it on WSL test)
 * let "make" create "d211adasweb_fuzz#" instead of "mv"
 * useful initial corpus and directory
 * Planned additional fuzz test:
  * vary HTTP2 request for HTTP2 server (in HTTP2 feature branch)
  * use internal function to bypass socket (bottleneck)
 * where to put fuzz corpus?

Note:
This test first starts a server, then launches an attack to this local server.
If you run this test on a system with endpoint protection software or some web traffic inspector installed,
this protection software may detect thousands of alarms during this test.
