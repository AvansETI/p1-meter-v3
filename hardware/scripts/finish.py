"""Fills the GND zones of a saved board and writes a DRC report."""
import sys

import pcbnew

path, report = sys.argv[1], sys.argv[2]
board = pcbnew.LoadBoard(path)
board.BuildConnectivity()
filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())
pcbnew.SaveBoard(path, board)
board = pcbnew.LoadBoard(path)
ok = pcbnew.WriteDRCReport(board, report, pcbnew.EDA_UNITS_MILLIMETRES, True)
print("drc written", ok)
