import os

input_file = "new-firmware.z1"
output_file = "firmware_data.h"

try:
    with open(input_file, "rb") as f_in, open(output_file, "w") as f_out:
        data = f_in.read()
        data = data[:20000]
        
        f_out.write("#ifndef FIRMWARE_DATA_H\n")
        f_out.write("#define FIRMWARE_DATA_H\n\n")
        f_out.write(f"#define FIRMWARE_SIZE {len(data)}\n\n")
        f_out.write("const unsigned char firmware_data[] = {\n")
        
        for i in range(0, len(data), 12):
            chunk = data[i:i+12]
            hex_str = ", ".join([f"0x{b:02X}" for b in chunk])
            if i + 12 < len(data):
                hex_str += ","
            f_out.write(f"    {hex_str}\n")
            
        f_out.write("};\n\n")
        f_out.write("#endif // FIRMWARE_DATA_H\n")
        
    print(f"Basarili: 20000 baytlik test dosyasi olusturuldu.")
except FileNotFoundError:
    print(f"Hata: '{input_file}' bulunamadi.")