Inflector = {}
Inflector.__index = Inflector

Inflector.ichidan = require("IchidanInflector")
Inflector.godan = require("GodanInflector")
Inflector.irregular = require("IrregularInflector")
Inflector.adji = require("IAdjectiveInflector")
Inflector.adjna = require("NaAdjectiveInflector")

return Inflector
