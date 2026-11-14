import math
def calculate_bound(n: int) ->float:
    return n * (math.pow(2, 1/n) - 1 )


with open("lookup_table.c", "w") as file:
    file.write("const double scheduling_bounds[256] = {")
    for i in range (0, 256):
        if i == 0:
            file.write("0, \n")
        else:
            file.write(f"{calculate_bound(i)}, \n")
    file.write("};\n")

    pass

