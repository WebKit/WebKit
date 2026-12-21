def main(request, response):
    file_input = request.POST.get(b"file_input")
    if not hasattr(file_input, "file"):
        return 400, [], b"file_input is not a file upload"
    return b"PASS" if file_input.file.read() == b"File to upload\n" else b"FAIL"
