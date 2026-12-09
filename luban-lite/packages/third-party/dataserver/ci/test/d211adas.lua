socket = require "socket"

local d211adas = {}

-- default params
d211adas.port=12345
d211adas.max_retry=100
d211adas.start_delay=0.1

function d211adas.start(docroot)
  -- TODO: use a property
  docroot = docroot or 'ci/test/01_basic/docroot'
  assert(io.popen('./d211adasweb'
  .. " -listening_ports " .. d211adas.port
  .. " -document_root " .. docroot
  .. " > /dev/null 2>&1 &"
  ))
  -- wait until the server answers
  for i=1,d211adas.max_retry do
    local s = socket.connect('127.0.0.1', d211adas.port)
    if s then
      s:close()
      break
    end
    socket.select(nil, nil, d211adas.start_delay) -- sleep
  end
end

function d211adas.stop()
  os.execute('killall d211adasweb')
  -- wait until the server port closes
  for i=1,d211adas.max_retry do
    local s = socket.connect('127.0.0.1', d211adas.port)
    if not s then
      break
    end
    s:close()
    socket.select(nil, nil, d211adas.start_delay) -- sleep
  end
end

return d211adas
