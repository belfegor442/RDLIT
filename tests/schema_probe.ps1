$ErrorActionPreference = 'Stop'
$utf8 = [System.Text.Encoding]::UTF8
$schema = @{
    type = 'object'
    properties = @{
        persons = @{
            type = 'array'
            items = @{
                type = 'object'
                properties = @{ name = @{type='string'}; evidence = @{type='string'} }
                required = @('name','evidence')
                additionalProperties = $false
            }
        }
        facts = @{
            type = 'array'
            items = @{
                type = 'object'
                properties = @{
                    subject_name = @{type='string'}
                    field = @{type='string';enum=@('birth_date','origin_country')}
                    value = @{type='string'}
                    evidence = @{type='string'}
                }
                required = @('subject_name','field','value','evidence')
                additionalProperties = $false
            }
        }
        review = @{
            type = 'array'
            items = @{
                type = 'object'
                properties = @{reason=@{type='string'};evidence=@{type='string'}}
                required = @('reason','evidence')
                additionalProperties = $false
            }
        }
    }
    required = @('persons','facts','review')
    additionalProperties = $false
}
$request = @{
    model = 'rdlit-extractor:0.1.1'
    prompt = 'Extract only explicit facts from this original input: Alexia tiene 14 años y nació el 24 de octubre de 2012. Return only the required JSON.'
    format = $schema
    stream = $false
    think = $false
    options = @{temperature=0;top_p=0.1;num_predict=256;num_ctx=4096}
} | ConvertTo-Json -Depth 30 -Compress
$bytes = $utf8.GetBytes($request)
$result = Invoke-RestMethod -Uri 'http://127.0.0.1:11434/api/generate' -Method Post -ContentType 'application/json; charset=utf-8' -Body $bytes -TimeoutSec 120
$result.response