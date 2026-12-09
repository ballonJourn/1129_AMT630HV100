#!/bin/sh

make clean
rm d211adasweb_fuzz?

make WITH_ALL=1 TEST_FUZZ=1
mv d211adasweb d211adasweb_fuzz1
make WITH_ALL=1 TEST_FUZZ=2
mv d211adasweb d211adasweb_fuzz2
make WITH_ALL=1 TEST_FUZZ=3
mv d211adasweb d211adasweb_fuzz3

echo ""
echo "====================="
echo "== Build completed =="
echo "====================="
echo ""

ls -halt d211adasweb*
md5sum d211adasweb_fuzz*

echo ""
echo "====================="
echo ""
