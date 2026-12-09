<html><body>

<h1>Lua Pages syntax test</h1>

<h2>Intro</h2>

<p>This is a test for the 
<a href="https://keplerproject.github.io/cgilua/manual.html#templates">Kepler Syntax of Lua Pages</a>, 
served by the
<a href="https://github.com/d211adasweb/d211adasweb/">D211adasWeb web server</a>.</p>

<p>
While the native D211adasWeb syntax for Lua pages is
<code>&lt;? script ?&gt;</code> and <code>&lt;?= expression ?&gt;</code>,
the "Kepler syntax" uses <code>&lt;?lua chunk ?&gt;</code>, <code>&lt;?lua= expression ?&gt;</code>, <code>&lt;% chunk %&gt;</code> and <code>&lt;%= expression %&gt;</code>.
</p>


<h2>Tags</h2>

<code>
&lt;? greeting = 'D211adasWeb' ?&gt;<br/>
&lt;strong&gt;&lt;?= greeting %&gt;&lt;/strong&gt;<br/>
</code><br/>
<? greeting = 'D211adasWeb' ?>
==> <strong><?= greeting ?></strong><br/>

<br/>
<code>
&lt;?lua greeting = 'Kepler' ?&gt;<br/>
&lt;strong&gt;&lt;?lua= greeting ?&gt;&lt;/strong&gt;<br/>
</code><br/>
<?lua greeting = 'Kepler' ?>
==> <strong><?lua= greeting ?></strong><br/>

<br/>
<code>
&lt;% greeting = 'Kepler %' ?&gt;<br/>
&lt;strong&gt;&lt;%= greeting %&gt;&lt;/strong&gt;<br/>
</code><br/>
<% greeting = 'Kepler %' %>
==> <strong><%= greeting %></strong><br/>

<h2>Loops</h2>

<ul>
   <% for key, value in pairs(mg.request_info) do %>
   <li><%= key %>: <%= value %></li>
   <% end %>
</ul>

</body></html>

