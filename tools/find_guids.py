"""Search a PE for known COM GUIDs (DirectPlay 4/8, DirectDraw, DirectSound...) and report file offsets."""
import sys, uuid
KNOWN = {
 "CLSID_DirectPlay":        "d1eb6d20-8923-11d0-9d97-00a0c90a43cb",
 "CLSID_DirectPlayLobby":   "2fe8f810-b2a5-11d0-a787-0000f803abfc",
 "IID_IDirectPlay2A":       "9d460581-3d22-11d0-a42e-00a0c905b1a9" ,
 "IID_IDirectPlay3A":       "133efe41-ccad-11d0-a2b2-0020afcb2e4b",
 "IID_IDirectPlay4A":       "0ab1c531-4745-11d1-a7a1-0000f803abfc",
 "IID_IDirectPlay4":        "0ab1c530-4745-11d1-a7a1-0000f803abfc",
 "IID_IDirectPlayLobby3A":  "2db72491-652c-11d1-a7a8-0000f803abfc",
 "DPSPGUID_TCPIP":          "36e95ee0-8577-11cf-960c-0080c7534e82",
 "DPSPGUID_IPX":            "685bc400-9d2c-11cf-a9cd-00aa006886e3",
 "CLSID_DirectPlay8Peer":   "286f484d-375e-4458-a272-b138e2f80a6a",
 "CLSID_DirectPlay8Client": "743f1dc6-5aba-429f-8bdf-c54d03253dc2",
 "CLSID_DirectPlay8Server": "da825e1b-6830-43d7-835d-0b5ad82956a2",
 "IID_IDirectPlay8Peer":    "5102dacf-241b-11d3-aea7-006097b01411",
 "CLSID_DirectMusicPerformance": "d2ac2881-b39b-11d1-8704-00600893b1bd",
 "CLSID_FilgraphManager/DShow":  "e436ebb3-524f-11ce-9f53-0020af0ba770",
}
data = open(sys.argv[1], "rb").read()
for name, g in KNOWN.items():
    b = uuid.UUID(g).bytes_le
    i = data.find(b)
    print(f"{name:32} {'FOUND at 0x%x' % i if i >= 0 else '-'}")
