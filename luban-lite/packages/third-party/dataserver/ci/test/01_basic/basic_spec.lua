d211adas = require "ci/test/d211adas"
local curl = require "cURL"

describe("d211adasweb basic", function()

  setup(function()
    d211adas.start()
  end)

  teardown(function()
    d211adas.stop()
  end)


  it("should serve a simple get request", function()

    local out = ""
    function capture(str)
      out = out .. str
    end

    local c = curl.easy()
      :setopt_url('http://localhost:' .. d211adas.port .. "/")
      :setopt_writefunction(capture)
      :perform()
    :close()

    --print('rescode:' .. c.getinfo(curl.INFO_RESPONSE_CODE))

    assert.are.equal('Index of', string.match(out, 'Index of'))
    assert.are.equal('01_basic_test_dir', string.match(out, '01_basic_test_dir'))
    assert.are.equal('01_basic_test_file', string.match(out, '01_basic_test_file'))
  end)

end)
