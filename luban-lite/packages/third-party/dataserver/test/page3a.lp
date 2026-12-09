HTTP/1.0 200 OK
Content-Type: text/html

<html><body>


<p>This is a test page of mg.include in a Lua server page, served by the
<a href="https://github.com/d211adasweb/d211adasweb/">D211adasWeb web server</a>.
</p><p>
<?
  script = "test/page2.lp"
  mg.write("Output of " .. script .. " (path type: \"abs\"):\n")
?>
</p><p>
<?
  mg.include(script, "abs")
?>
</p>

</body></html>
